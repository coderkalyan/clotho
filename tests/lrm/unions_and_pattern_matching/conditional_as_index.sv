// A conditional expression with a pattern selects by the value that its subject has when it is
// evaluated, also where the expression is an index (LRM 12.6.3, 11.4.11).
module t;
  logic [3:0] x;
  logic [7:0] w;
  initial begin
    x = 5;
    w = 0;
    w[(x matches 4'd5 ? 1 : 2)] = 1;
    $display("%b", w);
    x = 6;
    w = 0;
    w[(x matches 4'd5 ? 1 : 2)] = 1;
    $display("%b", w);
    w = 8'b0000_0100;
    $display("%b", w[(x matches 4'd5 ? 1 : 2)]);
  end
endmodule
