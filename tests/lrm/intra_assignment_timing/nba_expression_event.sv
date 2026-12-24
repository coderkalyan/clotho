// A pending assignment sees a change of any bit of a vector, and an edge of an expression.
module t;
  logic [7:0] v = 8'h00;
  bit a = 0, b = 0;
  int q = 0, r = 0;
  initial begin
    q <= repeat (2) @(v) 1;
    r <= @(posedge (a & b)) 1;
    #1 v[3] = 1'b1;
    a = 1;
    #1 $display("first vector=%0d", q);
    $display("first expression=%0d", r);
    v[3] = 1'b0;
    b = 1;
    #1 $display("second vector=%0d", q);
    $display("second expression=%0d", r);
  end
endmodule
