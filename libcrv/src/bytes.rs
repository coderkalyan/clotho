// SPDX-License-Identifier: MIT

//! Models as bytes.
//!
//! The bytes are [`FORMAT`], the number of expressions, the expressions in the order
//! they were made, the declarations of variables, the number of blocks, the
//! constraints with their blocks, and the variable orderings. Integers are
//! little-endian, and a list is its length followed by its elements.
//!
//! Reading makes the model again with a [`ModelBuilder`] and requires each call to
//! give exactly the expression that was read. So the builder is the only place that
//! says what a model may hold, and a model has one byte string.
//!
//! The bytes are only passed from the library to itself, so wrong ones are a mistake
//! of the caller and reading them panics.

use crate::model::{
    BinaryOperator, DistItem, Distribution, Expr, Guard, ListOperation, Model, ModelBuilder, Node,
    Ordering, SoftKind, UnaryOperator,
};
use crate::set::Range;
use crate::width::Width;

/// The number of the format, which changes whenever the meaning of the bytes does.
const FORMAT: u32 = 7;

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
const LIST: u8 = 9;

const HARD: u8 = 0;
const DIST: u8 = 1;
const SOFT: u8 = 2;
const SOFT_DIST: u8 = 3;
const DISABLE_SOFT: u8 = 4;

/// The message of the panic for bytes that are not those of a model.
const NOT_A_MODEL: &str = "not a model written by this version of the library";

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
                Node::List { .. } => LIST,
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
                Node::Table {
                    index,
                    entries,
                    missing,
                } => {
                    // Only joining makes one with `missing`, and no joined model is
                    // written.
                    assert!(!missing, "a model that was joined");
                    put_expr(&mut out, *index);
                    put_length(&mut out, entries.len());
                    for &entry in entries {
                        put_u64(&mut out, entry);
                    }
                }
                Node::List {
                    operation,
                    number,
                    operands,
                } => {
                    out.push(*operation as u8);
                    put_length(&mut out, self.list_members(*number as usize));
                    put_length(&mut out, operands.len());
                    for &operand in operands {
                        put_expr(&mut out, operand);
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
            put_u32(&mut out, self.block(id).index() as u32);
            let dist = self.dist(id);
            let Some(soft) = self.soft(id) else {
                match dist {
                    Some(dist) => {
                        out.push(DIST);
                        put_dist(&mut out, dist);
                    }
                    None => {
                        out.push(HARD);
                        put_expr(&mut out, expr);
                    }
                }
                continue;
            };
            match (&soft.kind, dist) {
                (SoftKind::Disable { guard, operands }, _) => {
                    out.push(DISABLE_SOFT);
                    put_guard(&mut out, *guard);
                    put_length(&mut out, operands.len());
                    for &operand in operands {
                        put_expr(&mut out, operand);
                    }
                }
                (SoftKind::Prefer { .. }, Some(dist)) => {
                    out.push(SOFT_DIST);
                    put_dist(&mut out, dist);
                }
                (
                    SoftKind::Prefer {
                        guard, condition, ..
                    },
                    None,
                ) => {
                    out.push(SOFT);
                    put_guard(&mut out, *guard);
                    put_expr(&mut out, *condition);
                }
            }
            put_length(&mut out, soft.priority.len());
            for &element in &soft.priority {
                put_u32(&mut out, element);
            }
        }
        put_length(&mut out, self.outputs().len());
        for &output in self.outputs() {
            put_expr(&mut out, output);
        }
        put_length(&mut out, self.orderings().len());
        for ordering in self.orderings() {
            put_u32(&mut out, ordering.block.index() as u32);
            for variables in [&ordering.before, &ordering.after] {
                put_length(&mut out, variables.len());
                for &variable in variables {
                    // There are no more variables than expressions.
                    put_u32(&mut out, variable as u32);
                }
            }
        }
        out
    }

    /// The model that [`to_bytes`](Self::to_bytes) gave these bytes for.
    ///
    /// Panics if there is none.
    pub fn from_bytes(bytes: &[u8]) -> Model {
        let mut input = Reader(bytes);
        let format = input.u32();
        assert!(
            format == FORMAT,
            "a model in format {format}, where this version of the library reads format {FORMAT}"
        );
        let count = input.u32();
        let mut builder = ModelBuilder::new();
        for _ in 0..count {
            input.expression(&mut builder);
        }
        for _ in 0..input.u32() {
            let number = input.u32() as usize;
            let inside = input.operand(&builder);
            require(builder.declare(number, inside));
        }
        builder.add_blocks(input.u32() as usize);
        for _ in 0..input.u32() {
            let block = builder.block_id(input.u32()).expect(NOT_A_MODEL);
            let kind = input.u8();
            if kind == HARD {
                let expr = input.operand(&builder);
                builder.constraint(block, expr);
                continue;
            }
            // What the constraint is made of: every expression that the builder makes
            // for it has been read.
            if kind == DIST || kind == SOFT_DIST {
                let guard = input.guard(&builder);
                let expr = input.operand(&builder);
                let items: Vec<DistItem> = input.list(|input| input.item(&builder));
                let priority: Option<Vec<u32>> =
                    (kind == SOFT_DIST).then(|| input.list(Reader::u32));
                let nodes = builder.model().nodes().len();
                match priority {
                    Some(priority) => {
                        builder.soft_dist_within(block, guard, expr, &items, &priority)
                    }
                    None => builder.dist_within(block, guard, expr, &items),
                };
                require(builder.model().nodes().len() == nodes);
                continue;
            }
            require(kind == SOFT || kind == DISABLE_SOFT);
            let guard = input.guard(&builder);
            let operands: Vec<Expr> = match kind {
                SOFT => vec![input.operand(&builder)],
                _ => input.list(|input| input.operand(&builder)),
            };
            let priority: Vec<u32> = input.list(Reader::u32);
            let nodes = builder.model().nodes().len();
            if kind == SOFT {
                builder.soft_within(block, guard, operands[0], &priority);
            } else {
                let variable = |&e: &Expr| matches!(builder.model().node(e), Node::Variable(_));
                require(operands.iter().all(variable));
                builder.disable(block, guard, &operands, &priority);
            }
            require(builder.model().nodes().len() == nodes);
        }
        for _ in 0..input.u32() {
            let output = input.operand(&builder);
            builder.output(output);
        }
        for _ in 0..input.u32() {
            let ordering = Ordering {
                block: builder.block_id(input.u32()).expect(NOT_A_MODEL),
                before: input.list(|input| input.u32() as usize),
                after: input.list(|input| input.u32() as usize),
            };
            require(builder.order(ordering));
        }
        require(input.0.is_empty());
        builder.finish()
    }
}

fn put_optional(out: &mut Vec<u8>, expr: Option<Expr>) {
    out.push(u8::from(expr.is_some()));
    expr.into_iter().for_each(|expr| put_expr(out, expr));
}

fn put_guard(out: &mut Vec<u8>, guard: Option<Guard>) {
    put_optional(out, guard.map(|guard| guard.live));
    if let Some(guard) = guard {
        put_expr(out, guard.on);
    }
}

fn put_dist(out: &mut Vec<u8>, dist: &Distribution) {
    put_guard(out, dist.guard);
    put_expr(out, dist.expr);
    put_length(out, dist.items.len());
    for item in &dist.items {
        match *item {
            DistItem::Default { within, weight } => {
                out.push(0);
                put_expr(out, within);
                put_expr(out, weight);
            }
            DistItem::Value {
                matches,
                value,
                weight,
            } => {
                out.push(1);
                for expr in [matches, value, weight] {
                    put_expr(out, expr);
                }
            }
            DistItem::Range {
                matches,
                low,
                high,
                weight,
                signed,
                each,
            } => {
                out.push(2 + u8::from(each) + 2 * u8::from(signed));
                for expr in [matches, low, high, weight] {
                    put_expr(out, expr);
                }
            }
        }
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

/// Panics unless the bytes are still those of a model.
fn require(holds: bool) {
    assert!(holds, "{NOT_A_MODEL}");
}

/// The bytes not yet read. Every method panics if they are too few.
struct Reader<'a>(&'a [u8]);

impl Reader<'_> {
    fn array<const N: usize>(&mut self) -> [u8; N] {
        let (head, rest) = self.0.split_first_chunk().expect(NOT_A_MODEL);
        self.0 = rest;
        *head
    }

    fn u8(&mut self) -> u8 {
        let [byte] = self.array();
        byte
    }

    fn u32(&mut self) -> u32 {
        u32::from_le_bytes(self.array())
    }

    fn u64(&mut self) -> u64 {
        u64::from_le_bytes(self.array())
    }

    /// A list. Its length is not trusted for an allocation: the elements are
    /// collected as they are read.
    fn list<T, C: FromIterator<T>>(&mut self, mut element: impl FnMut(&mut Self) -> T) -> C {
        let mut left = self.u32();
        // `from_fn` gives no size hint, so nothing is reserved for the length.
        std::iter::from_fn(|| {
            left = left.checked_sub(1)?;
            Some(element(self))
        })
        .collect()
    }

    fn ranges(&mut self) -> Box<[Range]> {
        self.list(|input| {
            let (low, high) = (input.u64(), input.u64());
            Range { low, high }
        })
    }

    /// An expression that the builder already has.
    fn operand(&mut self, builder: &ModelBuilder) -> Expr {
        builder.expression(self.u32()).expect(NOT_A_MODEL)
    }

    fn optional(&mut self, builder: &ModelBuilder) -> Option<Expr> {
        let present = self.u8();
        require(present <= 1);
        (present == 1).then(|| self.operand(builder))
    }

    /// What `put_guard` wrote.
    fn guard(&mut self, builder: &ModelBuilder) -> Option<Guard> {
        let live = self.optional(builder)?;
        let on = self.operand(builder);
        Some(Guard { live, on })
    }

    /// An item of a distribution.
    fn item(&mut self, builder: &ModelBuilder) -> DistItem {
        let kind = self.u8();
        if kind == 0 {
            return DistItem::Default {
                within: self.operand(builder),
                weight: self.operand(builder),
            };
        }
        if kind == 1 {
            return DistItem::Value {
                matches: self.operand(builder),
                value: self.operand(builder),
                weight: self.operand(builder),
            };
        }
        require(kind <= 5);
        DistItem::Range {
            matches: self.operand(builder),
            low: self.operand(builder),
            high: self.operand(builder),
            weight: self.operand(builder),
            each: (kind - 2) & 1 != 0,
            signed: (kind - 2) & 2 != 0,
        }
    }

    /// Reads one expression and makes it with `builder`.
    fn expression(&mut self, builder: &mut ModelBuilder) {
        let tag = self.u8();
        let width = Width::new(self.u8().into()).expect(NOT_A_MODEL);
        let start = builder.model().nodes().len();
        let node = match tag {
            VARIABLE => Node::Variable(builder.model().variables().len()),
            CONSTANT => Node::Constant(self.u64()),
            UNARY => {
                let operator = *UnaryOperator::ALL
                    .get(usize::from(self.u8()))
                    .expect(NOT_A_MODEL);
                let operand = self.operand(builder);
                Node::Unary { operator, operand }
            }
            BINARY => {
                let operator = *BinaryOperator::ALL
                    .get(usize::from(self.u8()))
                    .expect(NOT_A_MODEL);
                let left = self.operand(builder);
                let right = self.operand(builder);
                Node::Binary {
                    operator,
                    left,
                    right,
                }
            }
            SELECT => Node::Select {
                condition: self.operand(builder),
                then: self.operand(builder),
                otherwise: self.operand(builder),
            },
            INSIDE => Node::Inside {
                value: self.operand(builder),
                ranges: self.ranges(),
            },
            TABLE => Node::Table {
                index: self.operand(builder),
                entries: self.list(Self::u64),
                missing: false,
            },
            UNIQUE => Node::Unique(self.list(|input| input.operand(builder))),
            SUM => Node::Sum(self.list(|input| input.operand(builder))),
            LIST => {
                let operation = *ListOperation::ALL
                    .get(usize::from(self.u8()))
                    .expect(NOT_A_MODEL);
                let number = builder.model().lists();
                let members = self.u32() as usize;
                // Its own number, or that of an earlier list with members of its own.
                require(
                    members == number
                        || members < number && builder.model().list_members(members) == members,
                );
                let operands: Box<[Expr]> = self.list(|input| input.operand(builder));
                require(!operands.is_empty());
                let list = builder.add_list(members, operation, width, operands[0], &operands[1..]);
                let number = u32::try_from(number).expect(NOT_A_MODEL);
                let node = Node::List {
                    operation,
                    number,
                    operands,
                };
                require(
                    list.expr().index() == start
                        && builder.model().nodes()[start..] == [(node, width)],
                );
                return;
            }
            _ => panic!("{NOT_A_MODEL}"),
        };
        let expr = builder.rebuild(&node, width);
        require(expr.index() == start && builder.model().nodes()[start..] == [(node, width)]);
    }
}

#[cfg(test)]
mod tests;
