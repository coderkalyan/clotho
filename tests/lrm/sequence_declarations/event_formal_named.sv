// 16.8.1: an event formal takes a named event, and may be passed on to another event formal.
module top;
  event e;
  bit a;
  int n;
  bit [1:3] direct_hit, passed_hit;

  sequence inner(event ev);
    @(ev) a;
  endsequence

  sequence outer(event v);
    inner(v);
  endsequence

  cover property (inner(e)) direct_hit[n] = 1;
  cover property (outer(e)) passed_hit[n] = 1;

  initial begin
    for (n = 1; n <= 3; n++) begin
      a = (n != 2);
      #5 -> e;
      #5;
    end
    $display("direct:    %b", direct_hit);
    $display("passed on: %b", passed_hit);
  end
endmodule
