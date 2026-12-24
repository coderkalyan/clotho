// Forward typedefs of one name can be repeated, and can follow the definition.
module top;
  typedef t;
  typedef struct t;
  typedef struct packed {bit [2:0] a;} t;
  typedef t;
  typedef struct t;
  t v;
  initial begin
    v.a = 5;
    $display("bits %0d a %0d", $bits(v), v.a);
  end
endmodule
