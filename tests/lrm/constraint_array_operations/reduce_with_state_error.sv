// In a with expression, a random condition does not discard an error from state alone:
// RANDOM && ERROR is ERROR (Figure 18-3, ruling). The call returns 0 although every element
// could be 0, and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] d[2];
    bit [3:0] s[3] = '{1, 1, 1};
    int k = 5;
    constraint c { d.sum() with (int'(item > 0 && s[k] == 1)) == 0; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.d = '{8, 9};
    ret = c.randomize();
    $display("returned %0d: %0d %0d", ret, c.d[0], c.d[1]);
  end
endmodule
