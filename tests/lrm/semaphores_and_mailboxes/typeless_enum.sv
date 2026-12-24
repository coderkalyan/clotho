// 15.4.6, 6.22.2: an enumerated type is not equivalent to its base type or to
// another enumerated type.
module top;
  typedef enum {RED, GREEN} color_t;
  typedef enum {STOP, GO} light_t;

  mailbox m = new;
  color_t sent = GREEN, color;
  light_t light;
  int i, r;

  initial begin
    m.put(sent);
    r = m.try_get(i);
    $display("int: %0d", r < 0);
    r = m.try_get(light);
    $display("light_t: %0d", r < 0);
    r = m.try_get(color);
    $display("color_t: %0d, %0d", r > 0, color == GREEN);
  end
endmodule
