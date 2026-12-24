// 9.4.2 with 25.9: when v is given another instance during the wait, v.data is
// that instance's. It is an event at once only if the value differs.
interface bus_if;
  int data = 0;
endinterface

module top;
  bus_if a();
  bus_if b();
  bus_if c();
  virtual bus_if v;

  initial begin
    v = a;
    forever @(v.data) $display("change at %0d", $time);
  end

  initial begin
    #1 v = b;       // equal data
    #1 a.data = 7;  // no longer v's instance
    #1 b.data = 8;
    #1 c.data = 5;  // not yet v's instance
    #1 v = c;       // 8 to 5
  end
endmodule
