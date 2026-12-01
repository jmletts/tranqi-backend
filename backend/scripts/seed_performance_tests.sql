-- =============================================================================
-- TranQi - Script de Poblado Idempotente para Pruebas No Funcionales (JMeter)
-- Base de Datos: tranki_dev (PostgreSQL)
-- Cobertura:
--   NF-01: 50 usuarios con JWT, 50 cuentas activas y 50 tarjetas vinculadas.
--   NF-02: 100 buses/validadores (BUS-001..100 y BUS-201) y 1 Gestor de Flota.
--   NF-03: Entradas en blacklist_entries para validación de Rate Limiting.
--   NF-04: 300 tarjetas en inventario (IN_INVENTORY) listas para emisión continua.
--   NF-05: Datos consolidados para lectura (70%) y escritura (30%) durante 30 min.
-- Contraseña de todos los usuarios de prueba: "secret"
-- =============================================================================

DO $$
DECLARE
    v_user_uuid UUID;
    v_acc_uuid UUID;
    v_bus_uuid UUID;
    v_fleet_owner_uuid UUID := '80000000-0000-0000-0000-000000000001';
    v_test_acc_uuid UUID := '20000000-0000-0000-0000-000000000099';
    v_card_id TEXT;
    v_bus_id TEXT;
    v_plate TEXT;
    v_dni TEXT;
    v_bcrypt_secret TEXT := '$2a$10$Xptm5t81a3Lp48xZ8E0v0.N3W6SjT8/u3o8Q7Z2l5vNn9T1wFz3i6';
    i INTEGER;
BEGIN
    RAISE NOTICE '>>> Iniciando poblado de datos para Pruebas No Funcionales de TranQi...';

    -- -------------------------------------------------------------------------
    -- 1. GESTOR DE FLOTA (Requerido para NF-02, NF-05 en consulta de ganancias)
    -- DNI: 80000001 | Password: secret
    -- -------------------------------------------------------------------------
    INSERT INTO users (id, dni, name, phone, email, age, address, base_fare, password_hash)
    VALUES (
        v_fleet_owner_uuid,
        '80000001',
        'Gestor Flota Central TranQi',
        '988888888',
        'flota_central@tranqi.com',
        38,
        'Terminal Terrestre Cusco',
        'GENERAL',
        v_bcrypt_secret
    )
    ON CONFLICT (id) DO UPDATE SET
        dni = EXCLUDED.dni,
        password_hash = EXCLUDED.password_hash;

    DELETE FROM user_roles WHERE user_id = v_fleet_owner_uuid;
    INSERT INTO user_roles (user_id, role)
    VALUES 
        (v_fleet_owner_uuid, 'GESTOR_FLOTA'),
        (v_fleet_owner_uuid, 'USUARIO_FINAL')
    ON CONFLICT DO NOTHING;

    -- -------------------------------------------------------------------------
    -- 2. 50 USUARIOS FINALES + 50 CUENTAS + 50 TARJETAS (Para NF-01, NF-04, NF-05)
    -- DNIs: 70000001 .. 70000050 | Password: secret
    -- Cards: TRK-001 .. TRK-050
    -- -------------------------------------------------------------------------
    FOR i IN 1..50 LOOP
        v_user_uuid := ('10000000-0000-0000-0000-' || LPAD(i::text, 12, '0'))::UUID;
        v_acc_uuid  := ('20000000-0000-0000-0000-' || LPAD(i::text, 12, '0'))::UUID;
        v_dni       := '7000' || LPAD(i::text, 4, '0');
        v_card_id   := 'TRK-' || LPAD(i::text, 3, '0');

        -- Crear o actualizar Usuario
        INSERT INTO users (id, dni, name, phone, email, age, address, base_fare, password_hash)
        VALUES (
            v_user_uuid,
            v_dni,
            'Usuario JMeter ' || i,
            '9' || LPAD(i::text, 8, '0'),
            'jmeter_user_' || i || '@tranqi.com',
            25,
            'Av. De la Cultura ' || i,
            'GENERAL',
            v_bcrypt_secret
        )
        ON CONFLICT (id) DO UPDATE SET
            dni = EXCLUDED.dni,
            name = EXCLUDED.name,
            password_hash = EXCLUDED.password_hash;

        -- Rol
        DELETE FROM user_roles WHERE user_id = v_user_uuid;
        INSERT INTO user_roles (user_id, role)
        VALUES (v_user_uuid, 'USUARIO_FINAL')
        ON CONFLICT DO NOTHING;

        -- Cuenta Financiera con Saldo Inicial Holgado (S/ 500.00)
        INSERT INTO accounts (account_id, balance, debt_margin_limit, status, user_id, fare_category)
        VALUES (
            v_acc_uuid,
            500.00,
            -3.00,
            'ACTIVE',
            v_user_uuid,
            'GENERAL'
        )
        ON CONFLICT (account_id) DO UPDATE SET
            balance = 500.00,
            status = 'ACTIVE',
            user_id = v_user_uuid;

        -- Tarjeta Vinculada y Activa
        INSERT INTO cards (card_id, account_id, card_status, verification_number, security_code_hash, kiosk_agent_id, failed_link_attempts, alias)
        VALUES (
            v_card_id,
            v_acc_uuid,
            'ACTIVE',
            '1000' || LPAD(i::text, 8, '0'),
            'HASH_SECURITY_' || i,
            NULL,
            0,
            'Tarjeta JMeter ' || i
        )
        ON CONFLICT (card_id) DO UPDATE SET
            account_id = v_acc_uuid,
            card_status = 'ACTIVE';

        -- Sembrar 2 movimientos previos para que GET movements no responda vacío
        INSERT INTO account_movements_view (identifier, account_id, type, amount, movement_date, detail)
        VALUES 
            ('INIT-REC-' || v_card_id, v_acc_uuid, 'RECARGA', 50.00, NOW() - INTERVAL '1 day', 'Recarga Inicial de Prueba'),
            ('INIT-VIA-' || v_card_id, v_acc_uuid, 'VIAJE',   1.20,  NOW() - INTERVAL '2 hours', 'Viaje Urbano Inicial')
        ON CONFLICT (identifier) DO NOTHING;
    END LOOP;

    -- Tarjetas fijas adicionales auxiliares (TRK-TRIP, TRK-TEST)
    INSERT INTO accounts (account_id, balance, debt_margin_limit, status, user_id, fare_category)
    VALUES (v_test_acc_uuid, 1000.00, -3.00, 'ACTIVE', ('10000000-0000-0000-0000-000000000001')::UUID, 'GENERAL')
    ON CONFLICT (account_id) DO UPDATE SET balance = 1000.00, status = 'ACTIVE';

    INSERT INTO cards (card_id, account_id, card_status, verification_number, security_code_hash, kiosk_agent_id, failed_link_attempts, alias)
    VALUES 
        ('TRK-TRIP', v_test_acc_uuid, 'ACTIVE', '999900001111', 'HASH_TRIP', NULL, 0, 'Tarjeta Auxiliar Viajes'),
        ('TRK-TEST', v_test_acc_uuid, 'ACTIVE', '999900002222', 'HASH_TEST', NULL, 0, 'Tarjeta Auxiliar Pruebas')
    ON CONFLICT (card_id) DO UPDATE SET account_id = v_test_acc_uuid, card_status = 'ACTIVE';

    -- -------------------------------------------------------------------------
    -- 3. 100 BUSES REGISTRADOS + GANANCIAS (Para NF-02, NF-05)
    -- Buses: BUS-001 .. BUS-100 y BUS-201
    -- Placas: PLATE-001 .. PLATE-100 y PLATE-201
    -- Asignados al Gestor de Flota v_fleet_owner_uuid
    -- -------------------------------------------------------------------------
    FOR i IN 1..100 LOOP
        v_bus_uuid := ('30000000-0000-0000-0000-' || LPAD(i::text, 12, '0'))::UUID;
        v_bus_id   := 'BUS-' || LPAD(i::text, 3, '0');
        v_plate    := 'PLATE-' || LPAD(i::text, 3, '0');

        INSERT INTO buses (id, license_plate, hardware_id, public_key, owner_user_id)
        VALUES (
            v_bus_uuid,
            v_plate,
            v_bus_id,
            'ECDSA-PUB-KEY-TEST-' || i,
            v_fleet_owner_uuid
        )
        ON CONFLICT (id) DO UPDATE SET
            license_plate = EXCLUDED.license_plate,
            hardware_id = EXCLUDED.hardware_id,
            owner_user_id = v_fleet_owner_uuid;

        INSERT INTO fleet_earnings (id, license_plate, total_earnings)
        VALUES (
            ('40000000-0000-0000-0000-' || LPAD(i::text, 12, '0'))::UUID,
            v_plate,
            250.00
        )
        ON CONFLICT (id) DO UPDATE SET
            license_plate = EXCLUDED.license_plate,
            total_earnings = EXCLUDED.total_earnings;
    END LOOP;

    -- Bus especial BUS-201 / PLATE-201 (mencionado expresamente en los tests)
    INSERT INTO buses (id, license_plate, hardware_id, public_key, owner_user_id)
    VALUES (
        '30000000-0000-0000-0000-000000000201'::UUID,
        'PLATE-201',
        'BUS-201',
        'ECDSA-PUB-KEY-BUS-201',
        v_fleet_owner_uuid
    )
    ON CONFLICT (id) DO UPDATE SET
        license_plate = 'PLATE-201',
        hardware_id = 'BUS-201',
        owner_user_id = v_fleet_owner_uuid;

    INSERT INTO fleet_earnings (id, license_plate, total_earnings)
    VALUES (
        '40000000-0000-0000-0000-000000000201'::UUID,
        'PLATE-201',
        500.00
    )
    ON CONFLICT (id) DO UPDATE SET
        license_plate = 'PLATE-201',
        total_earnings = 500.00;

    -- -------------------------------------------------------------------------
    -- 4. 300 TARJETAS EN INVENTARIO (Para NF-04: Emisión masiva /api/v1/cards/issue)
    -- Tarjetas: TRK-INV-001 .. TRK-INV-300 en estado IN_INVENTORY
    -- -------------------------------------------------------------------------
    FOR i IN 1..300 LOOP
        v_card_id := 'TRK-INV-' || LPAD(i::text, 3, '0');

        INSERT INTO cards (card_id, account_id, card_status, verification_number, security_code_hash, kiosk_agent_id, failed_link_attempts, alias)
        VALUES (
            v_card_id,
            NULL,
            'IN_INVENTORY',
            NULL,
            NULL,
            NULL,
            0,
            NULL
        )
        ON CONFLICT (card_id) DO UPDATE SET
            card_status = CASE 
                WHEN cards.card_status = 'ACTIVE' THEN cards.card_status 
                ELSE 'IN_INVENTORY' 
            END;
    END LOOP;

    -- -------------------------------------------------------------------------
    -- 5. LISTA NEGRA (Para NF-03: Rate Limiting y Sincronización)
    -- Entradas con version = 1..10
    -- -------------------------------------------------------------------------
    FOR i IN 1..10 LOOP
        v_card_id := 'TRK-BL-' || LPAD(i::text, 3, '0');

        INSERT INTO blacklist_entries (card_id, reason, version, active, timestamp)
        VALUES (
            v_card_id,
            'DEBT',
            i,
            TRUE,
            NOW()
        )
        ON CONFLICT (card_id) DO UPDATE SET
            reason = 'DEBT',
            active = TRUE,
            version = i,
            timestamp = NOW();
    END LOOP;

    RAISE NOTICE '>>> Poblado de datos completado exitosamente:';
    RAISE NOTICE '    - 50 Usuarios Finales creados (DNI 70000001 a 70000050, password: secret)';
    RAISE NOTICE '    - 1 Gestor de Flota creado (DNI 80000001, password: secret)';
    RAISE NOTICE '    - 50 Cuentas y 50 Tarjetas vinculadas con saldo inicial S/ 500.00';
    RAISE NOTICE '    - 101 Buses registrados con sus placas y ganancias (BUS-001..100 y BUS-201)';
    RAISE NOTICE '    - 300 Tarjetas en inventario listas para emisión (TRK-INV-001 a 300)';
    RAISE NOTICE '    - 10 Entradas activas en la Lista Negra';
END $$;
