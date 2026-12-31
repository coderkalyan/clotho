// Two equal state elements in a unique group are a contradiction whatever the random member is
// (18.5.4). The call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] s[3] = '{1, 2, 1};
    constraint u { unique {x, s}; }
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
