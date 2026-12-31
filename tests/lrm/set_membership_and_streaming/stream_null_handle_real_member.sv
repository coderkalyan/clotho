// Ruling on 11.4.14.1: a null handle is skipped, so a real member in its class is no error.
module top;
  class D;
    byte a;
    real r;
  endclass
  D h;
  byte q [$] = '{8'h77};
  initial begin
    q = {>>{h}};
    $display("%0d", q.size());
  end
endmodule
