// A wait condition can become true because the handle is reassigned.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    b.x = 1;
    v = a;
    fork
      wait (v.x == 1) $display("%0d", $time);
      #5 v = b;
      #10 a.x = 1;
    join
  end
endmodule
