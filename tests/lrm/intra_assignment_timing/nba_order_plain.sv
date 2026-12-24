// A delayed update precedes a plain one executed at the due time, and follows an earlier one.
module t;
  int q = 0, a = 0, b = 0;
  int m [0:1] = '{0, 0};
  logic [7:0] v = 8'h00;
  initial begin
    q <= #5 1;
    v[5:2] <= #5 4'hf;
    m[1] <= #5 1;
    a <= #5 1;
    b <= #5 1;
    #4 b <= 2;
    #1 q <= 2;
    v[3:0] <= 4'h0;
    m[1] <= 2;
    #1 $display("whole %0d", q);
    $display("part-selects %h", v);
    $display("element %0d", m[1]);
    $display("another process %0d", a);
    $display("one step earlier %0d", b);
  end
  initial #5 a <= 2;
endmodule
