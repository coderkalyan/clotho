// 20.9, 6.24.3, 11.4.14.1: a class object is streamed as its data members,
// not as its handle.
module top;
  class item;
    bit [3:0] a;
    logic [3:0] b;
  endclass
  item c;
  initial begin
    c = new;
    c.a = 4'b0111;
    c.b = 4'bx001;
    $display("ones %0d", $countones(c));
    $display("zeros %0d", $countbits(c, '0));
    $display("isunknown %b", $isunknown(c));
  end
endmodule
