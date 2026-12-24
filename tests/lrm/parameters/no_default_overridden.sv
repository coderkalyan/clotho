// 6.20.1: parameters in a port list may lack a default when every instance supplies them.
module m #(parameter int W, type T, parameter V);
  task show();
    $display("%0d %0d %0d %0d", W, $bits(T), $bits(V), V);
  endtask
endmodule
module top;
  m #(3, byte, 8'd9) u1();
  m #(.V(4'd7), .T(shortint), .W(5)) u2();
  initial begin
    u1.show();
    u2.show();
  end
endmodule
