//! Números como se escrevem em português: 1.234 e 3,8.

pub fn inteiro(n: impl Into<u64>) -> String {
    let digitos = n.into().to_string();
    let mut s = String::with_capacity(digitos.len() + digitos.len() / 3);
    for (i, c) in digitos.chars().enumerate() {
        if i > 0 && (digitos.len() - i).is_multiple_of(3) {
            s.push('.');
        }
        s.push(c);
    }
    s
}

pub fn decimal(v: f64, casas: usize) -> String {
    format!("{v:.casas$}").replace('.', ",")
}

pub fn megas(bytes: u64) -> String {
    format!("{} MB", decimal(bytes as f64 / (1024.0 * 1024.0), 1))
}

pub fn por_cento(parte: f64, todo: f64) -> f64 {
    if todo > 0.0 { 100.0 * parte / todo } else { 0.0 }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn em_portugues() {
        assert_eq!(inteiro(7u32), "7");
        assert_eq!(inteiro(706u32), "706");
        assert_eq!(inteiro(6_706u32), "6.706");
        assert_eq!(inteiro(1_234_567u32), "1.234.567");
        assert_eq!(decimal(3.84, 1), "3,8");
        assert_eq!(megas(1_572_864), "1,5 MB");
        assert_eq!(por_cento(1.0, 0.0), 0.0);
    }
}
