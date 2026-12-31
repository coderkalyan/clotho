// Ruling on 6.24.3: a cast takes the members of the class of the handle, whatever object it refers to. A stream takes
// those of the object (11.4.14.1).
module top;
  typedef byte bytes_t [$];
  class B; byte a = 1; endclass
  class D extends B; byte b = 2; endclass
  D d;
  B h;
  bytes_t q;
  initial begin
    d = new;
    h = d;
    q = bytes_t'(h);
    $display("cast %0d", q.size());
    q = bytes_t'(B'(d));
    $display("upcast %0d, $bits %0d", q.size(), $bits(B'(d)));
    q = {>>{h}};
    $display("stream %0d, ones %0d", q.size(), $countones(h));
  end
endmodule
