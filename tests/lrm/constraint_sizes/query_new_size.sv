// Query functions in a constraint return the values for the size that this call has
// chosen, not for the size from before it.
module top;
  class C;
    int n;
    rand bit [7:0] a[];
    rand int bits, high, right;
    constraint sizes { a.size() == n; }
    constraint queries { bits == $bits(a); high == $high(a); right == $right(a); }
  endclass

  C c;
  int ok;

  task call(int n);
    c.n = n;
    ok = c.randomize();
    $display("ok=%0d size=%0d bits=%0d high=%0d right=%0d", ok, c.a.size(), c.bits,
             c.high, c.right);
  endtask

  initial begin
    c = new;
    c.a = new[1];
    call(4);
    call(2);
  end
endmodule
