// 10.6.2, 4.9.2: one release ends both forces of a variable that was forced twice. By a
// ruling on 10.6.2, the second force replaces the first, so the source of the first no
// longer reaches the variable.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] b = 4'd8;
  logic [3:0] v = 4'd1;

  initial begin
    force v = a;
    #1 $display("first force: %0d", v);
    force v = b;
    #1 $display("second force: %0d", v);
    a = 4'd6;
    #1 $display("first source changed: %0d", v);
    b = 4'd9;
    #1 $display("second source changed: %0d", v);
    release v;
    v = 4'd3;
    $display("released and written: %0d", v);
    #1 a = 4'd7;
    #1 $display("first source changed again: %0d", v);
    b = 4'd10;
    #1 $display("second source changed again: %0d", v);
  end
endmodule
