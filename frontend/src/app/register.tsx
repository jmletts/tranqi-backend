import React, { useState } from 'react';
import {
  View,
  StyleSheet,
  Text,
  Alert,
  ScrollView,
  TouchableOpacity,
  KeyboardAvoidingView,
  Platform,
} from 'react-native';
import { useRouter } from 'expo-router';
import { MainLayout } from '@presentation/components/MainLayout';
import { TextInputPill } from '@presentation/components/TextInputPill';
import { PillButton } from '@presentation/components/PillButton';
import { Theme } from '@/constants/theme';
import { AuthApiService } from '@infrastructure/api/AuthApiService';
import { AuthUseCases } from '@domain/useCases/AuthUseCases';
import { LogoTranqiCuad } from '@presentation/components/icons';

const authApi = new AuthApiService();
const authUseCases = new AuthUseCases(authApi);

interface FormErrors {
  dni?: string;
  name?: string;
  phone?: string;
  email?: string;
  age?: string;
  address?: string;
  baseFare?: string;
  passwordPlainText?: string;
}

const FARE_OPTIONS = ['General', 'Universitaria', 'Escolar'];

export default function RegisterScreen() {
  const router = useRouter();
  const [loading, setLoading] = useState(false);
  const [apiError, setApiError] = useState<string | null>(null);
  const [errors, setErrors] = useState<FormErrors>({});

  const [formData, setFormData] = useState({
    dni: '',
    name: '',
    phone: '',
    email: '',
    age: '',
    address: '',
    baseFare: '',
    passwordPlainText: '',
  });

  const clearError = (field: keyof FormErrors) => {
    if (errors[field]) {
      setErrors((prev) => ({ ...prev, [field]: undefined }));
    }
    if (apiError) {
      setApiError(null);
    }
  };

  // 1. DNI: solo números y exactamente 8 dígitos
  const handleDniChange = (text: string) => {
    const sanitized = text.replace(/\D/g, '').slice(0, 8);
    setFormData((prev) => ({ ...prev, dni: sanitized }));
    clearError('dni');
  };

  // 2. Nombre: solo letras y espacios, sin números ni símbolos
  const handleNameChange = (text: string) => {
    const sanitized = text.replace(/[^a-zA-ZáéíóúÁÉÍÓÚñÑ\s]/g, '');
    setFormData((prev) => ({ ...prev, name: sanitized }));
    clearError('name');
  };

  // 3. Teléfono: solo números y exactamente 9 dígitos
  const handlePhoneChange = (text: string) => {
    const sanitized = text.replace(/\D/g, '').slice(0, 9);
    setFormData((prev) => ({ ...prev, phone: sanitized }));
    clearError('phone');
  };

  // 4. Correo: sin espacios en blanco
  const handleEmailChange = (text: string) => {
    const sanitized = text.replace(/\s/g, '').toLowerCase();
    setFormData((prev) => ({ ...prev, email: sanitized }));
    clearError('email');
  };

  // 5. Edad: solo dígitos (máximo 3)
  const handleAgeChange = (text: string) => {
    const sanitized = text.replace(/\D/g, '').slice(0, 3);
    setFormData((prev) => ({ ...prev, age: sanitized }));
    clearError('age');
  };

  // 6. Dirección
  const handleAddressChange = (text: string) => {
    setFormData((prev) => ({ ...prev, address: text }));
    clearError('address');
  };

  // 7. Tarifa base
  const handleBaseFareChange = (text: string) => {
    setFormData((prev) => ({ ...prev, baseFare: text }));
    clearError('baseFare');
  };

  // 8. Contraseña
  const handlePasswordChange = (text: string) => {
    setFormData((prev) => ({ ...prev, passwordPlainText: text }));
    clearError('passwordPlainText');
  };

  const validateForm = (): boolean => {
    const nextErrors: FormErrors = {};

    // DNI: obligatorio y exactamente 8 dígitos
    const cleanDni = formData.dni.replace(/\D/g, '');
    if (!cleanDni) {
      nextErrors.dni = 'El DNI es obligatorio.';
    } else if (cleanDni.length !== 8) {
      nextErrors.dni = 'El DNI debe tener exactamente 8 dígitos numéricos.';
    }

    // Nombre completo: obligatorio y mínimo 3 caracteres
    if (!formData.name.trim()) {
      nextErrors.name = 'El nombre completo es obligatorio.';
    } else if (formData.name.trim().length < 3) {
      nextErrors.name = 'Ingresa un nombre válido (mínimo 3 letras).';
    }

    // Teléfono: obligatorio y exactamente 9 dígitos
    const cleanPhone = formData.phone.replace(/\D/g, '');
    if (!cleanPhone) {
      nextErrors.phone = 'El teléfono es obligatorio.';
    } else if (cleanPhone.length !== 9) {
      nextErrors.phone = 'El teléfono debe tener exactamente 9 dígitos numéricos.';
    }

    // Correo: formato válido de email
    const emailRegex = /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/;
    if (!formData.email.trim()) {
      nextErrors.email = 'El correo electrónico es obligatorio.';
    } else if (!emailRegex.test(formData.email.trim())) {
      nextErrors.email = 'Ingresa un correo electrónico válido (ej. usuario@correo.com).';
    }

    // Edad: número entero entre 5 y 120
    const ageNum = parseInt(formData.age, 10);
    if (!formData.age.trim()) {
      nextErrors.age = 'La edad es obligatoria.';
    } else if (isNaN(ageNum) || ageNum < 5 || ageNum > 120) {
      nextErrors.age = 'Ingresa una edad válida (entre 5 y 120 años).';
    }

    // Dirección: mínimo 4 caracteres
    if (!formData.address.trim()) {
      nextErrors.address = 'La dirección es obligatoria.';
    } else if (formData.address.trim().length < 4) {
      nextErrors.address = 'Ingresa una dirección válida (mínimo 4 caracteres).';
    }

    // Tarifa Base: obligatoria
    if (!formData.baseFare.trim()) {
      nextErrors.baseFare = 'Ingresa o selecciona la tarifa base.';
    }

    // Contraseña: al menos 6 caracteres
    if (!formData.passwordPlainText) {
      nextErrors.passwordPlainText = 'La contraseña es obligatoria.';
    } else if (formData.passwordPlainText.length < 6) {
      nextErrors.passwordPlainText = 'La contraseña debe tener al menos 6 caracteres.';
    }

    setErrors(nextErrors);
    return Object.keys(nextErrors).length === 0;
  };

  const handleRegister = async () => {
    setApiError(null);

    if (!validateForm()) {
      setApiError('Por favor revisa y corrige los campos indicados en rojo.');
      return;
    }

    try {
      setLoading(true);
      await authUseCases.executeRegister({
        ...formData,
        dni: formData.dni.trim(),
        name: formData.name.trim(),
        phone: formData.phone.trim(),
        email: formData.email.trim(),
        address: formData.address.trim(),
        age: parseInt(formData.age, 10) || 0,
      });

      Alert.alert('Éxito', 'Registro completado. Ahora puedes iniciar sesión.');
      if (router.canGoBack()) {
        router.back();
      } else {
        router.replace('/');
      }
    } catch (error: any) {
      const msg = error.message || 'Error al registrarse';
      setApiError(msg);
      Alert.alert('Error', msg);
    } finally {
      setLoading(false);
    }
  };

  const handleGoBack = () => {
    if (router.canGoBack()) {
      router.back();
    } else {
      router.replace('/');
    }
  };

  return (
    <MainLayout headerContent={<LogoTranqiCuad width={120} height={70} />}>
      <KeyboardAvoidingView
        style={styles.flexOne}
        behavior={Platform.OS === 'ios' ? 'padding' : undefined}
      >
        <ScrollView
          showsVerticalScrollIndicator={false}
          contentContainerStyle={styles.scrollContent}
          keyboardShouldPersistTaps="handled"
        >
          <View style={styles.formContainer}>
            <Text style={styles.title}>Crea tu Cuenta</Text>
            <Text style={styles.subtitle}>
              Completa tus datos para empezar a viajar de forma fácil y segura.
            </Text>

            {apiError ? (
              <View style={styles.apiErrorBanner}>
                <Text style={styles.apiErrorText}>{apiError}</Text>
              </View>
            ) : null}

            {/* DNI */}
            <TextInputPill
              testID="register-dni-input"
              placeholder="DNI (8 dígitos)"
              keyboardType="numeric"
              inputMode="numeric"
              maxLength={8}
              value={formData.dni}
              onChangeText={handleDniChange}
              error={errors.dni}
            />

            {/* Nombre Completo */}
            <TextInputPill
              testID="register-name-input"
              placeholder="Nombre Completo"
              value={formData.name}
              onChangeText={handleNameChange}
              autoCapitalize="words"
              error={errors.name}
            />

            {/* Teléfono */}
            <TextInputPill
              testID="register-phone-input"
              placeholder="Teléfono móvil (9 dígitos)"
              keyboardType="numeric"
              inputMode="numeric"
              maxLength={9}
              value={formData.phone}
              onChangeText={handlePhoneChange}
              error={errors.phone}
            />

            {/* Correo Electrónico */}
            <TextInputPill
              testID="register-email-input"
              placeholder="Correo Electrónico"
              keyboardType="email-address"
              inputMode="email"
              autoCapitalize="none"
              autoCorrect={false}
              value={formData.email}
              onChangeText={handleEmailChange}
              error={errors.email}
            />

            {/* Edad */}
            <TextInputPill
              testID="register-age-input"
              placeholder="Edad"
              keyboardType="numeric"
              inputMode="numeric"
              maxLength={3}
              value={formData.age}
              onChangeText={handleAgeChange}
              error={errors.age}
            />

            {/* Dirección */}
            <TextInputPill
              testID="register-address-input"
              placeholder="Dirección"
              value={formData.address}
              onChangeText={handleAddressChange}
              error={errors.address}
            />

            {/* Tarifa Base */}
            <View style={styles.fareContainer}>
              <TextInputPill
                testID="register-basefare-input"
                placeholder="Tarifa Base (ej. General, Universitaria)"
                value={formData.baseFare}
                onChangeText={handleBaseFareChange}
                error={errors.baseFare}
              />
              <View style={styles.fareQuickChips}>
                {FARE_OPTIONS.map((fare) => {
                  const isSelected =
                    formData.baseFare.toLowerCase() === fare.toLowerCase();
                  return (
                    <TouchableOpacity
                      key={fare}
                      style={[
                        styles.fareChip,
                        isSelected && styles.fareChipSelected,
                      ]}
                      onPress={() => handleBaseFareChange(fare)}
                      activeOpacity={0.7}
                    >
                      <Text
                        style={[
                          styles.fareChipText,
                          isSelected && styles.fareChipTextSelected,
                        ]}
                      >
                        {fare}
                      </Text>
                    </TouchableOpacity>
                  );
                })}
              </View>
            </View>

            {/* Contraseña */}
            <TextInputPill
              testID="register-password-input"
              placeholder="Contraseña (mínimo 6 caracteres)"
              secureTextEntry
              value={formData.passwordPlainText}
              onChangeText={handlePasswordChange}
              error={errors.passwordPlainText}
            />

            {/* Botones de acción */}
            <View style={styles.buttonContainer}>
              <PillButton
                testID="register-submit-button"
                title="Completar Registro"
                onPress={handleRegister}
                loading={loading}
              />
              <PillButton
                testID="register-back-button"
                title="Volver al Login"
                variant="outline"
                onPress={handleGoBack}
              />
            </View>
          </View>
        </ScrollView>
      </KeyboardAvoidingView>
    </MainLayout>
  );
}

const styles = StyleSheet.create({
  flexOne: {
    flex: 1,
  },
  scrollContent: {
    paddingBottom: Theme.spacing.xxl,
    paddingHorizontal: Theme.spacing.m,
  },
  formContainer: {
    width: '100%',
    maxWidth: 480,
    alignSelf: 'center',
  },
  title: {
    fontFamily: Theme.typography.family.black,
    fontSize: 26,
    color: Theme.colors.background.dark,
    textAlign: 'center',
    marginBottom: Theme.spacing.xs,
    marginTop: Theme.spacing.s,
  },
  subtitle: {
    fontFamily: Theme.typography.family.regular,
    fontSize: 14,
    color: Theme.colors.ui.textSecondary,
    textAlign: 'center',
    marginBottom: Theme.spacing.l,
    lineHeight: 20,
  },
  apiErrorBanner: {
    backgroundColor: '#FDECEA',
    borderColor: Theme.colors.status.expense,
    borderWidth: 1,
    borderRadius: Theme.borderRadius.cardSmall,
    padding: Theme.spacing.m,
    marginBottom: Theme.spacing.m,
  },
  apiErrorText: {
    fontFamily: Theme.typography.family.medium,
    fontSize: 13,
    color: Theme.colors.status.expense,
    textAlign: 'center',
  },
  fareContainer: {
    width: '100%',
  },
  fareQuickChips: {
    flexDirection: 'row',
    gap: 8,
    marginTop: -8,
    marginBottom: Theme.spacing.m,
    flexWrap: 'wrap',
  },
  fareChip: {
    paddingHorizontal: 12,
    paddingVertical: 6,
    borderRadius: 20,
    borderWidth: 1,
    borderColor: Theme.colors.background.dark,
    backgroundColor: Theme.colors.background.white,
  },
  fareChipSelected: {
    backgroundColor: Theme.colors.primary.yellow,
    borderColor: Theme.colors.background.dark,
  },
  fareChipText: {
    fontFamily: Theme.typography.family.medium,
    fontSize: 12,
    color: Theme.colors.background.dark,
  },
  fareChipTextSelected: {
    fontFamily: Theme.typography.family.bold,
    color: Theme.colors.background.dark,
  },
  buttonContainer: {
    marginTop: Theme.spacing.m,
    gap: Theme.spacing.m,
  },
});
