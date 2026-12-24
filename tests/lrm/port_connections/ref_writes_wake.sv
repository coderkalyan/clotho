// 23.3.3.2, 9.4.2: a write outside to the variable of a ref port is a change of the
// port, and wakes a process waiting on it in that instance alone, also when it
// comes from a run-time bit select or a delayed nonblocking assignment. Writing
// the same value again is no change.
module watch(ref logic [7:0] r);
  int n = 0;
  logic [7:0] last;
  always @(r) begin
    n = n + 1;
    last = r;
  end
endmodule

module top;
  logic [7:0] a = 8'h00, b = 8'h00;
  int i;
  watch c0(a);
  watch c1(b);

  initial begin
    #1 i = 3;
    a[i] = 1'b1;
    #1 a[i] = 1'b1;
    b <= #2 8'h07;
    #1 i = 5;
    a[i] = 1'b1;
    #3 $display("bit select: changes %0d last %h", c0.n, c0.last);
    $display("nonblocking: changes %0d last %h", c1.n, c1.last);
  end
endmodule
