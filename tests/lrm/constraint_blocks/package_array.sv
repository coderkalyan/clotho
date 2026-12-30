// The array identifier has a package scope.
package limits;
  int used[$] = {1, 2};
endpackage

module top;
  class C;
    rand bit [2:0] x;
    constraint c { foreach (limits::used[i]) x != limits::used[i]; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
