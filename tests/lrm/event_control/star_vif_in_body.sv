// 9.4.2.2 with 25.9, by ruling: @* waits for a virtual interface member and for
// the virtual interface, also where @* is in a procedure's body.
interface bus_if;
  int data = 0;
endinterface

module top;
  bus_if a();
  bus_if b();
  virtual bus_if v = a;
  int y;

  initial forever begin
    @* y = v.data;
    $display("y=%0d at %0d", y, $time);
  end

  initial begin
    #1 a.data = 1;
    #1 v = b;  // 1 to 0
    #1 b.data = 2;
  end
endmodule
