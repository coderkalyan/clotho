// LRM 9.4.5, 10.4.2: two updates of one variable due at one time are two events, in the order of
// their statements. Each edge between them is seen (9.4.2).
module top;
  logic a = 0;
  int rose = 0, fell = 0, r = 0, s = 0;
  always @(posedge a) rose++;
  always @(negedge a) fell++;

  initial begin
    a <= #1 1;
    a <= #1 0;
    s <= repeat (2) @(a) 1;
    #2;
    $display("rose %0d fell %0d a %b s %0d", rose, fell, a, s);

    // One from a delay and one that is not, both of time 3.
    r <= repeat (2) @(a) 1;
    a <= #1 1;
    #1 a <= 0;
    #1 $display("a %b r %0d", a, r);
  end
endmodule
