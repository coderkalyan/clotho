// 11.4.14.3: x and z are kept in a 4-state property and become 0 in a 2-state one.
module top;
  class C;
    bit [7:0] a;
    logic [7:0] b;
  endclass
  C c = new;
  logic [15:0] v;
  initial begin
    {>>{c}} = 16'hxzx5;
    v = {>>{c}};
    $display("%h %h %h", c.a, c.b, v);
  end
endmodule
