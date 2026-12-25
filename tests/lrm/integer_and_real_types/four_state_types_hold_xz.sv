// 6.3.1, 6.11.2: logic, reg, integer and time store 0, 1, x and z in each bit.
module top;
  logic   [3:0] l;
  reg     [3:0] r;
  integer       i;
  time          t;
  initial begin
    l = 4'b01xz;
    r = 4'b01xz;
    i = {28'b0, 4'b01xz};
    t = {4'b01xz, 60'b0};
    $display("logic %b", l);
    $display("reg %b", r);
    $display("integer %b", i[3:0]);
    $display("time %b", t[63:60]);
  end
endmodule
