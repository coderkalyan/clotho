// 6.20.3: ports and variables take the type of a type parameter in each instance.
module ma #(parameter type T = shortint, parameter int W = 2)
           (input logic [W-1:0] i, output T o);
  T j;
  assign o = i;
  task show();
    j = 32767;
    j++;
    $display("%0d %0d %0d", $bits(i), $bits(o), j);
  endtask
endmodule
module top;
  logic [3:0] v = 4'hF;
  shortint o1;
  int o2;
  ma u1(v[1:0], o1);
  ma #(.T(int), .W(4)) u2(v, o2);
  initial begin
    #1;
    u1.show();
    u2.show();
    $display("%0d %0d", o1, o2);
  end
endmodule
