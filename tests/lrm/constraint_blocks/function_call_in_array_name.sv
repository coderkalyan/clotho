module top;
  class Cfg;
    int q[$] = {1, 2};
  endclass

  class C;
    rand bit [2:0] x;
    Cfg cfg;

    function new();
      cfg = new;
    endfunction

    function Cfg get_cfg();
      return cfg;
    endfunction

    constraint c {
      foreach (get_cfg().q[i]) x != i;
    }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d", ok);
  end
endmodule
