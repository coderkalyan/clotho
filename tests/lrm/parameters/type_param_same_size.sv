// 6.20.3: types of equal size still differ in sign and in whether they hold x.
module m #(type T = int);
  T v = 8'h80;
  T w = 8'bx;
  task show(string name);
    $display("%s %b %b", name, v < 0, w);
  endtask
endmodule
module top;
  m #(byte) u1();
  m #(bit [7:0]) u2();
  m #(logic [7:0]) u3();
  m #(logic signed [7:0]) u4();
  initial begin
    u1.show("byte");
    u2.show("bit");
    u3.show("logic");
    u4.show("logic signed");
  end
endmodule
