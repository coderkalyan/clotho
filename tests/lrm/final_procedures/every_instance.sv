// A final procedure runs once for each instance of its module, at any depth, and
// uses that instance's variables. Whichever is last prints the sum.
package tally;
  int done = 0;
  int sum = 0;
endpackage

module leaf #(parameter int ID = 0);
  int v;

  initial v = ID;

  final begin
    tally::sum += v;
    tally::done++;
    if (tally::done == 2) $display("sum=%0d", tally::sum);
  end
endmodule

module middle;
  leaf #(10) deep();
endmodule

module top;
  leaf #(1) shallow();
  middle m();

  initial #5 $finish;
endmodule
