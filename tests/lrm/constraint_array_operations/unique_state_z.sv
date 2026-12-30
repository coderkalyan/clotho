// A z bit in a state element of a unique group is an evaluation error (18.3, 18.5.4). The call
// returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand logic [3:0] x;
    logic [3:0] s[2] = '{4'b0z00, 4'd1};
    constraint u { unique {x, s}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 9;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
