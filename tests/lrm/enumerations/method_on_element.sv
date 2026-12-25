// 6.19.5, 5.13: the methods apply to elements, members and properties of an enumerated type.
module top;
  typedef enum {red, green, blue} color_t;
  class Holder;
    color_t c;
  endclass
  color_t fixed [2];
  color_t dynamic [];
  color_t queue [$];
  color_t assoc [int];
  struct {
    int n;
    color_t c;
  } s;
  Holder h;
  initial begin
    fixed[0] = green;
    fixed[1] = blue;
    for (int i = 0; i < 2; i++) $display("fixed %s", fixed[i].name());
    dynamic = new[2];
    dynamic[1] = green;
    $display("dynamic %s", dynamic[1].name());
    queue.push_back(red);
    queue.push_back(blue);
    $display("queue %s", queue[1].name());
    assoc[7] = green;
    $display("associative %s", assoc[7].name());
    s.c = blue;
    $display("structure %s", s.c.name());
    h = new;
    h.c = green;
    $display("property %s", h.c.name());
  end
endmodule
