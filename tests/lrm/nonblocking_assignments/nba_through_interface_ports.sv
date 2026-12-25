// 10.4.2, 25.3: one nonblocking statement in two instances updates the interface that
// each instance is connected to.
interface bus;
  logic [7:0] d;
endinterface

module driver(bus b, input var int k);
  initial begin
    #1;
    #(k);
    b.d <= 8'd10 + k[7:0];
    #1 b.d <= 8'd20 + k[7:0];
  end
endmodule

module top;
  bus b0();
  bus b1();
  driver u0(.b(b0), .k(1));
  driver u1(.b(b1), .k(5));

  initial begin
    #5 $display("first done: %0d %b", b0.d, b1.d);
    #5 $display("both done: %0d %0d", b0.d, b1.d);
  end
endmodule
