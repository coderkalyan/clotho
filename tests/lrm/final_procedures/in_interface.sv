// A final procedure may be an item of an interface.
interface bus;
  int n = 0;

  final $display("interface final n=%0d", n);
endinterface

module top;
  bus b();

  initial begin
    b.n = 4;
    #5 $finish;
  end
endmodule
