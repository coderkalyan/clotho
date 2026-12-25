// 21.3.4.3: the integer conversions read into enumerated and packed aggregate
// types. A 2-state destination takes 0 for x and z (6.11.2).
module top;
  typedef enum logic [1:0] {RED, GREEN, BLUE} color_t;
  typedef struct packed { logic [3:0] hi; logic [7:0] lo; } pair_t;
  integer code;
  color_t e;
  pair_t p;
  logic [1:0][3:0] a;
  bit [3:0] t;
  initial begin
    code = $sscanf("2", "%d", e);    $display("enum %0d %s", code, e.name());
    code = $sscanf("abc", "%h", p);  $display("struct %0d %h %h", code, p.hi, p.lo);
    code = $sscanf("5a", "%h", a);   $display("array %0d %h %h", code, a[1], a[0]);
    code = $sscanf("1xz1", "%b", t); $display("bit %0d %b", code, t);
  end
endmodule
