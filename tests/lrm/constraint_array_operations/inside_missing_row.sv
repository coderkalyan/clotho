// `inside` over a row that does not exist is an evaluation error (18.5.7.1, 18.5.12). Each
// call fails and changes nothing.
module t;
  class Item;
    int k = 0;
  endclass

  class C;
    rand bit [3:0] m[2][3];
    int i = 7;
    integer u = 'x;
    Item h;
    rand bit [3:0] x;
    constraint index { x inside {m[i]}; }
    constraint unknown { x inside {m[u]}; }
    constraint handle { x inside {m[h.k]}; }
    constraint slice { x inside {m[i][0:1]}; }
  endclass

  C c = new;
  int ret;

  initial begin
    for (int b = 0; b < 4; b++) begin
      c.constraint_mode(0);
      case (b)
        0: c.index.constraint_mode(1);
        1: c.unknown.constraint_mode(1);
        2: c.handle.constraint_mode(1);
        3: c.slice.constraint_mode(1);
      endcase
      c.x = 9;
      ret = c.randomize();
      $display("%0d: returned %0d, x %0d", b, ret, c.x);
    end
  end
endmodule
