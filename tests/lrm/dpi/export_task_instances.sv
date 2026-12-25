// 35.8, 13.3.2: an exported task running in two instances keeps their state apart.
module m #(parameter int ID = 0, parameter int D = 1);
  int total = ID;
  export "DPI-C" task step;
  task step(input int v, output int o);
    #D total = total + v;
    #2 o = total;
  endtask
endmodule

module t;
  m #(100, 1) u0();
  m #(200, 2) u1();
  int a, b;
  initial begin
    fork
      u0.step(1, a);
      u1.step(2, b);
    join
    $display("both: time %0d a=%0d b=%0d", $time, a, b);
    u0.step(10, a);
    $display("again: time %0d a=%0d", $time, a);
  end
endmodule
