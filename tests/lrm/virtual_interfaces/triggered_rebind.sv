// wait (v.e.triggered) is evaluated again when the handle is reassigned.
interface bus;
  event e;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = a;
    fork
      wait (v.e.triggered) $display("%0d", $time);
      begin
        #5;
        -> b.e;
        v = b;
      end
    join
  end
endmodule
