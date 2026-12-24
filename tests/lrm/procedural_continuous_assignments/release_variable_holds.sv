// 10.6.2: a released variable that nothing drives keeps its value until the next
// procedural assignment, whether or not it was forced. A release ends only the force of
// the variable it names.
module top;
  logic [3:0] a = 4'd9;
  logic [3:0] v = 4'd1;
  logic [3:0] p = 4'd1;
  logic [3:0] q = 4'd1;

  initial begin
    v = 4'd3;
    release v;
    #1 $display("released but never forced: %0d", v);
    force v = a;
    #1 v = 4'd4;
    #1 $display("written while forced: %0d", v);
    release v;
    $display("released: %0d", v);
    #1 a = 4'd5;
    #1 $display("a changed: %0d", v);
    v = 4'd2;
    #1 $display("written: %0d", v);

    force p = 4'd9;
    force q = 4'd10;
    #1 release p;
    p = 4'd3;
    q = 4'd4;
    #1 $display("two forced, first released, both written: %0d %0d", p, q);
  end
endmodule
