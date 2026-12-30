// pre_randomize() sees the old size, and post_randomize() the array with its new
// size and elements.
module top;
  class C;
    int n;
    rand bit [7:0] d[];
    constraint sizes { d.size() == n; }
    constraint elements { foreach (d[i]) d[i] == 10 + i; }
    function void pre_randomize();
      $display("pre: size=%0d", d.size());
    endfunction
    function void post_randomize();
      $display("post: size=%0d last=%0d", d.size(), d[d.size() - 1]);
    endfunction
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.n = 3;
    ok = c.randomize();
    $display("ok=%0d", ok);
    c.n = 1;
    ok = c.randomize();
    $display("ok=%0d", ok);
  end
endmodule
