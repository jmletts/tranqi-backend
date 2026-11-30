package com.tranki.backend.blacklist.application;

import com.tranki.backend.account.domain.AccountRepository;
import com.tranki.backend.blacklist.application.port.out.BlacklistEventPublisherPort;
import com.tranki.backend.card.domain.CardRepository;
import com.tranki.backend.shared.domain.events.BlacklistRemovalOrderEvent;
import com.tranki.backend.shared.domain.events.RechargeConfirmedEvent;
import com.tranki.backend.shared.domain.events.TripProcessedSuccessfullyEvent;
import org.springframework.context.event.EventListener;
import org.springframework.stereotype.Component;

@Component
public class BlacklistRemovalEventHandler {

    private final PublishBlacklistUpdateUseCase publishBlacklistUpdateUseCase;
    private final BlacklistEventPublisherPort eventPublisher;
    private final AccountRepository accountRepository;
    private final CardRepository cardRepository;

    public BlacklistRemovalEventHandler(PublishBlacklistUpdateUseCase publishBlacklistUpdateUseCase,
                                        BlacklistEventPublisherPort eventPublisher,
                                        AccountRepository accountRepository,
                                        CardRepository cardRepository) {
        this.publishBlacklistUpdateUseCase = publishBlacklistUpdateUseCase;
        this.eventPublisher = eventPublisher;
        this.accountRepository = accountRepository;
        this.cardRepository = cardRepository;
    }

    @EventListener
    public void onBlacklistRemovalOrder(BlacklistRemovalOrderEvent event) {
        if (event.cardId() != null && !event.cardId().isBlank()) {
            publishBlacklistUpdateUseCase.removeBlock(event.cardId());
        }
    }

    @EventListener
    public void onRechargeConfirmed(RechargeConfirmedEvent event) {
        if (event.cardId() == null || event.cardId().isBlank() || event.accountId() == null) {
            return;
        }
        accountRepository.findById(event.accountId()).ifPresent(account ->
                eventPublisher.publishCardBalanceSync(event.cardId(), account.getBalance().amount())
        );
    }

    @EventListener
    public void onTripProcessed(TripProcessedSuccessfullyEvent event) {
        if (event.cardId() == null || event.cardId().isBlank()) {
            return;
        }
        cardRepository.findById(event.cardId()).ifPresent(card ->
                accountRepository.findById(card.getAccountId()).ifPresent(account ->
                        eventPublisher.publishCardBalanceSync(card.getCardId(), account.getBalance().amount())
                )
        );
    }
}
