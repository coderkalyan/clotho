// The index is read after pre_randomize() has run. Before the first call it is
// -1, which is not a valid index.
module top;
  class C;
    rand bit [1:0] a[3];
    int k = -1;

    function void pre_randomize();
      k++;
    endfunction

    constraint c {
      a[k] == 3;
      foreach (a[i]) i != k -> a[i] == 1;
    }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    repeat (3) begin
      ok = c.randomize();
      $display("ok=%0d k=%0d a=%0d %0d %0d", ok, c.k, c.a[0], c.a[1], c.a[2]);
    end
  end
endmodule
