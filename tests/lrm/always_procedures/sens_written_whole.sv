// 9.2.2.2.1 b): writing the whole of m writes m[1] too, so m[1] is not in the
// list. The nonblocking update of m comes after the run and starts no other.
module top;
  int m [2];
  int a, y;

  always_comb begin
    m <= '{default: a};
    y = m[1];
  end

  initial begin
    #1 a = 5;
    #1 $display("m[1]=%0d y=%0d", m[1], y);
    a = 6;
    #1 $display("m[1]=%0d y=%0d", m[1], y);
  end
endmodule
