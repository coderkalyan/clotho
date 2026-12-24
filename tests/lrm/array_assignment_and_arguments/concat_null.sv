module top;
  class thing_c;
    int id;
  endclass
  thing_c one;
  thing_c more [1];
  thing_c h [$];
  initial begin
    one = new;
    one.id = 4;
    more[0] = new;
    more[0].id = 5;
    h = {null, one, more};
    $display("%0d: %b %0d %0d", h.size(), h[0] == null, h[1].id, h[2].id);
    $finish;
  end
endmodule
