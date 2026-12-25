// SPDX-License-Identifier: MIT

//! Models as bytes.
//!
//! The bytes are [`FORMAT`], the number of expressions, the expressions in the order
//! they were made, and the constraints. Integers are little-endian, and a list is its
//! length followed by its elements.
//!
//! Reading makes the model again with a [`ModelBuilder`] and requires each call to
//! give exactly the expression that was read. So the builder is the only place that
//! says what a model may hold, and a model has one byte string.

use std::error::Error;
use std::fmt;
use std::ops::RangeInclusive;

use crate::model::{BinaryOperator, Expr, Model, ModelBuilder, Node, UnaryOperator};
use crate::width::Width;

/// The number of the format, which changes whenever the meaning of the bytes does.
const FORMAT: u32 = 1;

// What the first byte of an expression says it is. Its width is the second.
const VARIABLE: u8 = 0;
/// A variable with declared values, together with the Boolean that says it has one.
const VARIABLE_IN: u8 = 1;
const CONSTANT: u8 = 2;
const UNARY: u8 = 3;
const BINARY: u8 = 4;
const SELECT: u8 = 5;
const INSIDE: u8 = 6;
const TABLE: u8 = 7;
const UNIQUE: u8 = 8;
const SUM: u8 = 9;

/// Every unary operator, at the position of its byte.
const UNARY_OPERATORS: [UnaryOperator; 5] = {
    use UnaryOperator::*;
    [Not, ZeroExtend, SignExtend, Truncate, CountOnes]
};

/// Every binary operator, at the position of its byte.
const BINARY_OPERATORS: [BinaryOperator; 18] = {
    use BinaryOperator::*;
    [
        Subtract,
        Multiply,
        DivideUnsigned,
        RemainderUnsigned,
        DivideSigned,
        RemainderSigned,
        And,
        Or,
        Xor,
        ShiftLeft,
        ShiftRight,
        ShiftRightSigned,
        Concat,
        Equal,
        Less,
        LessSigned,
        LogicalAnd,
        LogicalOr,
    ]
};

/// The bytes given to [`Model::from_bytes`] are not those of a model.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub struct InvalidBytes;

impl fmt::Display for InvalidBytes {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("not a model written by this version of the library")
    }
}

impl Error for InvalidBytes {}

impl Model {
    /// The model as bytes, the same for the same model on every platform. Only the
    /// version of the library that wrote them reads them: the format is not stable.
    pub fn to_bytes(&self) -> Vec<u8> {
        let mut out = Vec::new();
        put_u32(&mut out, FORMAT);
        put_length(&mut out, self.nodes().len());
        let mut nodes = self.nodes().iter();
        while let Some((node, width)) = nodes.next() {
            let declared = match *node {
                Node::Variable(number) => self.declared(number),
                _ => None,
            };
            let tag = match node {
                Node::Variable(_) if declared.is_some() => VARIABLE_IN,
                Node::Variable(_) => VARIABLE,
                Node::Constant(_) => CONSTANT,
                Node::Unary { .. } => UNARY,
                Node::Binary { .. } => BINARY,
                Node::Select { .. } => SELECT,
                Node::Inside { .. } => INSIDE,
                Node::Table { .. } => TABLE,
                Node::Unique(_) => UNIQUE,
                Node::Sum(_) => SUM,
            };
            // A width is at most 64.
            out.extend([tag, width.bits() as u8]);
            match node {
                Node::Variable(_) => {
                    if let Some(declared) = declared {
                        let Node::Inside { ranges, .. } = self.node(declared) else {
                            unreachable!("declared values are an `inside`");
                        };
                        put_ranges(&mut out, ranges);
                        // The builder makes it right after the variable.
                        nodes.next();
                    }
                }
                Node::Constant(value) => put_u64(&mut out, *value),
                Node::Unary { operator, operand } => {
                    out.push(*operator as u8);
                    put_expr(&mut out, *operand);
                }
                Node::Binary {
                    operator,
                    left,
                    right,
                } => {
                    out.push(*operator as u8);
                    put_expr(&mut out, *left);
                    put_expr(&mut out, *right);
                }
                Node::Select {
                    condition,
                    then,
                    otherwise,
                } => {
                    put_expr(&mut out, *condition);
                    put_expr(&mut out, *then);
                    put_expr(&mut out, *otherwise);
                }
                Node::Inside { value, ranges } => {
                    put_expr(&mut out, *value);
                    put_ranges(&mut out, ranges);
                }
                Node::Table { index, entries } => {
                    put_expr(&mut out, *index);
                    put_length(&mut out, entries.len());
                    for &entry in entries {
                        put_u64(&mut out, entry);
                    }
                }
                Node::Unique(operands) | Node::Sum(operands) => {
                    put_length(&mut out, operands.len());
                    for &operand in operands {
                        put_expr(&mut out, operand);
                    }
                }
            }
        }
        put_length(&mut out, self.constraints().count());
        for (_, expr) in self.constraints() {
            put_expr(&mut out, expr);
        }
        out
    }

    /// The model that [`to_bytes`](Self::to_bytes) gave these bytes for, or an error
    /// if there is none.
    pub fn from_bytes(bytes: &[u8]) -> Result<Model, InvalidBytes> {
        let mut input = Reader(bytes);
        require(input.u32()? == FORMAT)?;
        let count = input.u32()? as usize;
        let mut builder = ModelBuilder::new();
        while builder.model().nodes().len() < count {
            input.expression(&mut builder)?;
        }
        require(builder.model().nodes().len() == count)?;
        for _ in 0..input.u32()? {
            let expr = input.operand(&builder)?;
            builder.constraint(expr);
        }
        require(input.0.is_empty())?;
        builder.finish().map_err(|_| InvalidBytes)
    }
}

fn put_u32(out: &mut Vec<u8>, value: u32) {
    out.extend(value.to_le_bytes());
}

fn put_u64(out: &mut Vec<u8>, value: u64) {
    out.extend(value.to_le_bytes());
}

fn put_length(out: &mut Vec<u8>, length: usize) {
    put_u32(
        out,
        u32::try_from(length).expect("a list too long to store"),
    );
}

fn put_expr(out: &mut Vec<u8>, expr: Expr) {
    put_u32(out, expr.number());
}

fn put_ranges(out: &mut Vec<u8>, ranges: &[RangeInclusive<u64>]) {
    put_length(out, ranges.len());
    for range in ranges {
        put_u64(out, *range.start());
        put_u64(out, *range.end());
    }
}

/// An error unless `holds`.
fn require(holds: bool) -> Result<(), InvalidBytes> {
    if holds { Ok(()) } else { Err(InvalidBytes) }
}

/// The bytes not yet read. Every method fails if they are too few.
struct Reader<'a>(&'a [u8]);

impl Reader<'_> {
    fn array<const N: usize>(&mut self) -> Result<[u8; N], InvalidBytes> {
        let (head, rest) = self.0.split_first_chunk().ok_or(InvalidBytes)?;
        self.0 = rest;
        Ok(*head)
    }

    fn u8(&mut self) -> Result<u8, InvalidBytes> {
        self.array().map(|[byte]| byte)
    }

    fn u32(&mut self) -> Result<u32, InvalidBytes> {
        self.array().map(u32::from_le_bytes)
    }

    fn u64(&mut self) -> Result<u64, InvalidBytes> {
        self.array().map(u64::from_le_bytes)
    }

    /// A list. Its length is not trusted for an allocation: the elements are
    /// collected as they are read.
    fn list<T, C: FromIterator<T>>(
        &mut self,
        mut element: impl FnMut(&mut Self) -> Result<T, InvalidBytes>,
    ) -> Result<C, InvalidBytes> {
        let length = self.u32()?;
        (0..length).map(|_| element(self)).collect()
    }

    fn ranges(&mut self) -> Result<Box<[RangeInclusive<u64>]>, InvalidBytes> {
        self.list(|input| Ok(input.u64()?..=input.u64()?))
    }

    /// An expression that the builder already has.
    fn operand(&mut self, builder: &ModelBuilder) -> Result<Expr, InvalidBytes> {
        builder.expression(self.u32()?).ok_or(InvalidBytes)
    }

    /// Reads one expression and makes it with `builder`.
    fn expression(&mut self, builder: &mut ModelBuilder) -> Result<(), InvalidBytes> {
        let tag = self.u8()?;
        let width = Width::new(self.u8()?.into()).ok_or(InvalidBytes)?;
        let start = builder.model().nodes().len();
        let number = builder.model().variables().len();
        let node = match tag {
            VARIABLE => Node::Variable(number),
            VARIABLE_IN => {
                let ranges = self.ranges()?;
                let value = builder.variable_in(width, &ranges).expr();
                let inside = Node::Inside { value, ranges };
                let made = [(Node::Variable(number), width), (inside, Width::BOOLEAN)];
                return require(builder.model().nodes()[start..] == made);
            }
            CONSTANT => Node::Constant(self.u64()?),
            UNARY => {
                let operator = *UNARY_OPERATORS
                    .get(usize::from(self.u8()?))
                    .ok_or(InvalidBytes)?;
                let operand = self.operand(builder)?;
                Node::Unary { operator, operand }
            }
            BINARY => {
                let operator = *BINARY_OPERATORS
                    .get(usize::from(self.u8()?))
                    .ok_or(InvalidBytes)?;
                let left = self.operand(builder)?;
                let right = self.operand(builder)?;
                Node::Binary {
                    operator,
                    left,
                    right,
                }
            }
            SELECT => Node::Select {
                condition: self.operand(builder)?,
                then: self.operand(builder)?,
                otherwise: self.operand(builder)?,
            },
            INSIDE => Node::Inside {
                value: self.operand(builder)?,
                ranges: self.ranges()?,
            },
            TABLE => Node::Table {
                index: self.operand(builder)?,
                entries: self.list(Self::u64)?,
            },
            UNIQUE => Node::Unique(self.list(|input| input.operand(builder))?),
            SUM => Node::Sum(self.list(|input| input.operand(builder))?),
            _ => return Err(InvalidBytes),
        };
        builder.rebuild(&node, width);
        require(builder.model().nodes()[start..] == [(node, width)])
    }
}

#[cfg(test)]
mod tests;
