// Ruling on 11.4.14: a stream assigned to a struct with a queue is zero-filled on the right until the queue has whole elements.
module top;
  typedef struct {
    byte h;
    shortint p [$];
  } last_t;
  typedef struct {
    shortint p [$];
    byte z;
  } first_t;
  last_t s;
  first_t t;
  initial begin
    s = {>>{32'h01020304}};
    $display("queue last %h %0d: %h %h", s.h, s.p.size(), s.p[0], s.p[1]);
    t = {>>{32'h01020304}};
    $display("queue first %0d: %h %h z %h", t.p.size(), t.p[0], t.p[1], t.z);
  end
endmodule
