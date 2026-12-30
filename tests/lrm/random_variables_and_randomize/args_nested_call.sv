// 18.11, 18.6.2: an argument list applies to its own call only, not to a call
// that a hook makes, nor does the list of that call apply to the outer one. A
// correct simulator fails with probability below 6 * 2**-64.
class Node;
  rand bit [63:0] x, y;
  Node other;
  bit list_nested;
  int nested;
  function void pre_randomize();
    if (other != null) begin
      if (list_nested) nested = other.randomize(x);
      else nested = other.randomize();
    end
  endfunction
endclass

module top;
  Node a = new, b = new;
  int ok;

  function void reset();
    a.x = 3; a.y = 4; b.x = 3; b.y = 4;
  endfunction

  function void show(string what);
    $display("%s: ok=%0d nested=%0d a=%0d %0d b=%0d %0d", what, ok, a.nested,
             a.x != 3, a.y != 4, b.x != 3, b.y != 4);
  endfunction

  initial begin
    a.other = b;
    reset();
    ok = a.randomize(x);
    show("outer list");
    a.list_nested = 1;
    reset();
    ok = a.randomize();
    show("nested list");
  end
endmodule
