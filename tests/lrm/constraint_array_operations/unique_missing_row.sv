// `unique` over a row that does not exist is an evaluation error (18.5.7.1, 18.5.12). Each
// call fails and changes nothing.
module t;
  class C;
    rand bit [3:0] m[2][3];
    int i = 7;
    integer u = 'x;
    rand bit [3:0] x;
    constraint index { unique { m[i] }; }
    constraint unknown { unique { m[u], x }; }
    constraint second { unique { m[0], m[i] }; }
  endclass

  C c = new;
  int ret;

  initial begin
    for (int b = 0; b < 3; b++) begin
      c.constraint_mode(0);
      case (b)
        0: c.index.constraint_mode(1);
        1: c.unknown.constraint_mode(1);
        2: c.second.constraint_mode(1);
      endcase
      c.x = 9;
      ret = c.randomize();
      $display("%0d: returned %0d, x %0d", b, ret, c.x);
    end
  end
endmodule
