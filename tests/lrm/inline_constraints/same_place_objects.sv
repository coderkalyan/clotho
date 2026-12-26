// One call that randomizes objects of different classes uses the constraints of each object
// (18.5.2, 18.7).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class Even extends Base;
    constraint parity { x[0] == 0; }
  endclass

  class Odd extends Base;
    constraint parity { x[0] == 1; }
  endclass

  Base list[3];
  Even even;
  Odd odd;
  int ret;

  initial begin
    even = new;
    odd = new;
    list[0] = even;
    list[1] = odd;
    list[2] = even;
    foreach (list[i]) begin
      ret = list[i].randomize() with { x inside {10 * i, 10 * i + 1}; };
      $display("returned %0d: %0d", ret, list[i].x);
    end
  end
endmodule
