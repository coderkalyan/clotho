// 8.9, 10.6.2: a static property is one variable, however it is reached.
class holder;
  static logic [1:0] v;
endclass

module top;
  logic a = 1'b0;
  holder h = new;
  assign holder::v[0] = a;
  initial begin
    h.v[1] = 1'b1;
    force holder::v = 2'b01; // illegal
  end
endmodule
