// Ruling on 11.4.14.1 with 8.9: a local static property is not streamed, so it does not make the stream illegal.
module top;
  class C;
    local static byte s = 8'h09;
    byte a = 8'h01;
  endclass
  C c;
  byte q [$];
  initial begin
    c = new;
    q = {>>{c}};
    $display("%0d: %h", q.size(), q[0]);
  end
endmodule
