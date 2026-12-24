// 6.20.1, 23.10.1: an interface has a parameter port list, set by its instance or by a defparam.
interface bus #(AW = 4, type T = byte);
  logic [AW-1:0] addr;
  T data;
  localparam int AB = $bits(addr);
  localparam int DB = $bits(data);
endinterface
module top;
  bus b0();
  bus #(8, int) b1();
  bus b2();
  defparam b2.AW = 6;
  initial begin
    $display("%0d %0d", b0.AB, b0.DB);
    $display("%0d %0d", b1.AB, b1.DB);
    $display("%0d %0d", b2.AB, b2.DB);
  end
endmodule
