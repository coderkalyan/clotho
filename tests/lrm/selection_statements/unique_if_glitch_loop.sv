// 12.4.2.1: when always_comb is executed again in the same time step, all the
// violations of its loop are discarded. At time 1, a and not_a are both 111
// until the #0 resumes, which is after always_comb has reacted to a.
module top;
  logic [2:0] a = 3'b000, not_a = 3'b111;
  logic [2:0] b = 3'b101, c = 3'b011;
  logic [2:0] z;

  always_comb begin
    z = '0;
    for (int j = 0; j < 3; j++)
      unique if (a[j])   z[j] = b[j];
      else if (not_a[j]) z[j] = c[j];
  end

  initial begin
    #1 $display("a=%b z=%b", a, z);
    a = 3'b111;
    #0 not_a = 3'b000;
    #1 $display("a=%b z=%b", a, z);
  end
endmodule
