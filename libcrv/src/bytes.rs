// SPDX-License-Identifier: MIT

//! Models as bytes.
//!
//! The bytes are [`FORMAT`], the number of expressions, the expressions in the order
//! they were made, the declarations of variables, the number of blocks, the
//! constraints with their blocks, the variable orderings, the distributions, the soft constraints and the
//! `disable soft` items. Integers are little-endian, and a list is its
//! length followed by its elements.
//!
//! Reading makes the model again with a [`ModelBuilder`] and requires each call to
//! give exactly the expression that was read. So the builder is the only place that
//! says what a model may hold, and a model has one byte string.

use std::error::Error;
use std::fmt;

use crate::model::{
    BinaryOperator, Disable, Distribution, Expr, Model, ModelBuilder, Node, Soft, UnaryOperator,
    VariableOrdering, Weighted,
};
use crate::set::Range;
use crate::width::Width;

/// The number of the format, which changes whenever the meaning of the bytes does.
const FORMAT: u32 = 4;

// What the first byte of an expression says it is. Its width is the second.
const VARIABLE: u8 = 0;
const CONSTANT: u8 = 1;
const UNARY: u8 = 2;
const BINARY: u8 = 3;
const SELECT: u8 = 4;
const INSIDE: u8 = 5;
const TABLE: u8 = 6;
const UNIQUE: u8 = 7;
const SUM: u8 = 8;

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
        for (node, width) in self.nodes() {
            let tag = match node {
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
                Node::Variable(_) => {}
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
        put_length(&mut out, self.declared().len());
        for &(number, inside) in self.declared() {
            // There are no more variables than expressions.
            put_u32(&mut out, number as u32);
            put_expr(&mut out, inside);
        }
        put_length(&mut out, self.blocks());
        put_length(&mut out, self.constraints().count());
        for (id, expr) in self.constraints() {
            // A block has a number below that of blocks.
            put_u32(&mut out, self.block(id).index() as u32);
            put_expr(&mut out, expr);
        }
        put_length(&mut out, self.orderings().len());
        for ordering in self.orderings() {
            put_u32(&mut out, ordering.block.index() as u32);
            for variables in [&ordering.before, &ordering.after] {
                put_length(&mut out, variables.len());
                for &variable in variables {
                    put_u32(&mut out, variable);
                }
            }
        }
        put_length(&mut out, self.dists().len());
        for dist in self.dists() {
            // There are fewer than 2^32 constraints.
            put_u32(&mut out, dist.constraint.index() as u32);
            out.push(u8::from(dist.guard.is_some()));
            if let Some(guard) = dist.guard {
                put_expr(&mut out, guard);
            }
            put_expr(&mut out, dist.expr);
            out.push(u8::from(dist.signed));
            put_length(&mut out, dist.items.len());
            for item in &dist.items {
                out.push(u8::from(item.bounds.is_some()));
                if let Some((low, high)) = item.bounds {
                    put_expr(&mut out, low);
                    put_expr(&mut out, high);
                }
                put_expr(&mut out, item.weight);
                out.push(u8::from(item.per_value));
            }
        }
        put_length(&mut out, self.softs().len());
        for soft in self.softs() {
            // There are fewer than 2^32 constraints.
            put_u32(&mut out, soft.constraint.index() as u32);
            put_expr(&mut out, soft.mentions);
        }
        put_length(&mut out, self.disables().len());
        for disable in self.disables() {
            put_u32(&mut out, disable.position as u32);
            put_u32(&mut out, disable.block.index() as u32);
            out.push(u8::from(disable.guard.is_some()));
            if let Some(guard) = disable.guard {
                put_expr(&mut out, guard);
            }
            put_length(&mut out, disable.variables.len());
            for &variable in &disable.variables {
                put_u32(&mut out, variable);
            }
        }
        out
    }

    /// The model that [`to_bytes`](Self::to_bytes) gave these bytes for, or an error
    /// if there is none.
    pub fn from_bytes(bytes: &[u8]) -> Result<Model, InvalidBytes> {
        let mut input = Reader(bytes);
        require(input.u32()? == FORMAT)?;
        let count = input.u32()?;
        let mut builder = ModelBuilder::new();
        for _ in 0..count {
            input.expression(&mut builder)?;
        }
        for _ in 0..input.u32()? {
            let number = input.u32()? as usize;
            let inside = input.operand(&builder)?;
            require(builder.declare(number, inside))?;
        }
        builder.add_blocks(input.u32()? as usize);
        for _ in 0..input.u32()? {
            let block = builder.block_id(input.u32()?).ok_or(InvalidBytes)?;
            let expr = input.operand(&builder)?;
            builder.constraint(block, expr);
        }
        for _ in 0..input.u32()? {
            let ordering = VariableOrdering {
                block: builder.block_id(input.u32()?).ok_or(InvalidBytes)?,
                before: input.list(Reader::u32)?,
                after: input.list(Reader::u32)?,
            };
            require(builder.order(ordering))?;
        }
        for _ in 0..input.u32()? {
            let dist = input.distribution(&builder)?;
            require(builder.add_distribution(dist))?;
        }
        for _ in 0..input.u32()? {
            let soft = Soft {
                constraint: builder.constraint_id(input.u32()?).ok_or(InvalidBytes)?,
                mentions: input.operand(&builder)?,
            };
            require(builder.add_soft(soft))?;
        }
        for _ in 0..input.u32()? {
            let position = input.u32()? as usize;
            let block = builder.block_id(input.u32()?).ok_or(InvalidBytes)?;
            let disable = Disable {
                position,
                block,
                guard: input.flag()?.then(|| input.operand(&builder)).transpose()?,
                variables: input.list(Reader::u32)?,
            };
            require(builder.add_disable(disable))?;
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

fn put_ranges(out: &mut Vec<u8>, ranges: &[Range]) {
    put_length(out, ranges.len());
    for range in ranges {
        put_u64(out, range.low);
        put_u64(out, range.high);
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

    fn ranges(&mut self) -> Result<Box<[Range]>, InvalidBytes> {
        self.list(|input| {
            let (low, high) = (input.u64()?, input.u64()?);
            Ok(Range { low, high })
        })
    }

    fn flag(&mut self) -> Result<bool, InvalidBytes> {
        match self.u8()? {
            0 => Ok(false),
            1 => Ok(true),
            _ => Err(InvalidBytes),
        }
    }

    fn distribution(&mut self, builder: &ModelBuilder) -> Result<Distribution, InvalidBytes> {
        let constraint = builder.constraint_id(self.u32()?).ok_or(InvalidBytes)?;
        let guard = self.flag()?.then(|| self.operand(builder)).transpose()?;
        let expr = self.operand(builder)?;
        let signed = self.flag()?;
        let items = self.list(|input| {
            let bounds = if input.flag()? {
                Some((input.operand(builder)?, input.operand(builder)?))
            } else {
                None
            };
            Ok(Weighted {
                bounds,
                weight: input.operand(builder)?,
                per_value: input.flag()?,
            })
        })?;
        Ok(Distribution {
            constraint,
            guard,
            expr,
            signed,
            items,
        })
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
        let node = match tag {
            VARIABLE => Node::Variable(builder.model().variables().len()),
            CONSTANT => Node::Constant(self.u64()?),
            UNARY => {
                let operator = *UnaryOperator::ALL
                    .get(usize::from(self.u8()?))
                    .ok_or(InvalidBytes)?;
                let operand = self.operand(builder)?;
                Node::Unary { operator, operand }
            }
            BINARY => {
                let operator = *BinaryOperator::ALL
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
        let expr = builder.rebuild(&node, width);
        require(expr.index() == start && builder.model().nodes()[start..] == [(node, width)])
    }
}

#[cfg(test)]
mod tests;
