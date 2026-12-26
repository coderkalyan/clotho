// Every random variable in the expression of an argument is solved first. The variable can also
// appear next to the call in the same constraint (18.5.11).
module t;
  class C;
    rand bit [2:0] a, b;
    rand bit [4:0] sum, joined, both;
    function bit [4:0] same(bit [4:0] v);
      return v;
    endfunction
    constraint c {
      sum == same(a + b);
      joined == same({a, b[0]});
      both == a + same(a);
    }
  endclass

  C c;
  int failures;
  bit sum_ok, joined_ok, both_ok;

  initial begin
    c = new;
    sum_ok = 1;
    joined_ok = 1;
    both_ok = 1;
    repeat (500) begin
      if (c.randomize() != 1) failures++;
      if (c.sum != c.a + c.b) sum_ok = 0;
      if (c.joined != {c.a, c.b[0]}) joined_ok = 0;
      if (c.both != 2 * c.a) both_ok = 0;
    end
    $display("failures: %0d", failures);
    $display("sum: %b", sum_ok);
    $display("concatenation: %b", joined_ok);
    $display("argument beside the call: %b", both_ok);
  end
endmodule
