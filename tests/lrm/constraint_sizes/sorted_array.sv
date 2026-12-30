// The example of 18.5.7.1: a size of 1 to 10 and sorted elements. The guard uses
// the size that was chosen, so the last element has no successor to exceed.
module top;
  class C;
    rand int A[];
    constraint c1 { A.size inside {[1:10]}; }
    constraint c2 { foreach (A[k]) (k < A.size - 1) -> A[k + 1] > A[k]; }
  endclass

  C c;
  bit [11:0] sizes;
  int fails, unsorted;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      for (int i = 1; i < c.A.size(); i++) if (c.A[i] <= c.A[i - 1]) unsorted++;
      if (c.A.size() < 11) sizes[c.A.size()] = 1;
      else sizes[11] = 1;
    end
    $display("fails=%0d unsorted=%0d sizes=%b", fails, unsorted, sizes);
  end
endmodule
