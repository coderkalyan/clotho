// A reduction reads every element, so an x in one is an error even where 0 & x is 0
// (18.3, 11.3.5, ruling). The call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] n;
    logic [3:0] s[2] = '{4'd0, 4'bxxxx};
    constraint c { n == s.and(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
