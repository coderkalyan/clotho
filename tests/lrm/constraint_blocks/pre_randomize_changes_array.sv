// The size and the elements are read after pre_randomize() has run.
module top;
  class C;
    rand bit [7:0] x;
    int q[$];
    int n;

    function void pre_randomize();
      n += 10;
      q.push_back(n);
    endfunction

    constraint c { foreach (q[i]) (i == q.size() - 1) -> x == q[i]; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    repeat (3) begin
      ok = c.randomize();
      $display("ok=%0d x=%0d", ok, c.x);
    end
  end
endmodule
