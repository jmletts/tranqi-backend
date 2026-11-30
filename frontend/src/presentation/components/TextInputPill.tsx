import React from 'react';
import {
  TextInput,
  StyleSheet,
  TextInputProps,
  View,
  Text,
  StyleProp,
  ViewStyle,
} from 'react-native';
import { Theme } from '@/constants/theme';

export interface TextInputPillProps extends TextInputProps {
  error?: string;
  containerStyle?: StyleProp<ViewStyle>;
}

export const TextInputPill = ({
  error,
  containerStyle,
  style,
  ...props
}: TextInputPillProps) => {
  return (
    <View style={[styles.wrapper, containerStyle]}>
      <TextInput
        testID={props.testID}
        style={[
          styles.input,
          error ? styles.inputError : null,
          style,
        ]}
        placeholderTextColor={Theme.colors.ui.textSecondary}
        {...props}
      />
      {error ? <Text style={styles.errorText}>{error}</Text> : null}
    </View>
  );
};

const styles = StyleSheet.create({
  wrapper: {
    width: '100%',
    marginBottom: Theme.spacing.m,
  },
  input: {
    height: 52,
    borderRadius: Theme.borderRadius.pill,
    borderWidth: 1.5,
    borderColor: Theme.colors.background.dark,
    backgroundColor: Theme.colors.background.white,
    paddingHorizontal: Theme.spacing.l,
    fontFamily: Theme.typography.family.medium,
    fontSize: 15,
    color: Theme.colors.background.dark,
  },
  inputError: {
    borderColor: Theme.colors.status.expense,
    borderWidth: 2,
  },
  errorText: {
    fontFamily: Theme.typography.family.medium,
    fontSize: 12,
    color: Theme.colors.status.expense,
    marginTop: 4,
    marginLeft: Theme.spacing.m,
  },
});

