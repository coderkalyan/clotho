// 6.20.4, 23.10.2.1: the ordered list skips a localparam, which follows the parameter it depends on.
module my_mem;
  parameter addr_width = 16;
  localparam mem_size = 1 << addr_width;
  parameter data_width = 8;
endmodule
module top;
  my_mem u0();
  my_mem #(12, 16) u1();
  initial begin
    $display("%0d %0d %0d", u0.addr_width, u0.mem_size, u0.data_width);
    $display("%0d %0d %0d", u1.addr_width, u1.mem_size, u1.data_width);
  end
endmodule
