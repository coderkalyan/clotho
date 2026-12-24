// A struct type matches itself, by declaration or by name, and never another of the same contents.
module top;
  struct packed {int A; int B;} AB1, AB2;
  struct packed {int A; int B;} AB3;
  typedef struct packed {int A; int B;} ab_t;
  typedef struct packed {int A; int B;} other_t;
  typedef ab_t renamed_t;
  ab_t v;
  localparam bit same_statement = type(AB1) == type(AB2);
  localparam bit other_statement = type(AB1) == type(AB3);
  localparam bit object = type(v) == type(ab_t);
  localparam bit renamed = type(renamed_t) == type(ab_t);
  localparam bit other_name = type(other_t) == type(ab_t);
  initial begin
    $display("same statement %b", same_statement);
    $display("other statement %b", other_statement);
    $display("object %b", object);
    $display("renamed %b", renamed);
    $display("other name %b", other_name);
  end
endmodule
