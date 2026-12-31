// An x element of an array used as a set is an error also where the value on the left is
// random: it is no wildcard (18.3). The call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] x;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    constraint c { x inside {s}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
