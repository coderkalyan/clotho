// 23.10.3: a value is converted to the range that the final value of another parameter gives.
module m;
  parameter p = 1;
  parameter [p:0] p2 = 4;
  task show(string name);
    $display("%s %0d %0d", name, $bits(p2), p2);
  endtask
endmodule
module top;
  m u0();
  m #(3) u1();
  m #(.p2(31), .p(3)) u2();
  m u3();
  defparam u3.p2 = 31;
  defparam u3.p = 3;
  initial begin
    u0.show("default");
    u1.show("range");
    u2.show("both");
    u3.show("both by defparam");
  end
endmodule
