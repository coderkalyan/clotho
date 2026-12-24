// 11.4.5: == on queues gives x only when unknown bits leave the relation open; a
// definite difference in another element, or in other bits of the same element,
// gives 0. === compares x as a value.
module top;
  logic [3:0] a[$] = {4'bxxxx, 4'd1};
  logic [3:0] b[$] = {4'd5, 4'd1};
  logic [3:0] c[$] = {4'd5, 4'd2};
  logic [3:0] d[$] = {4'bxxxx, 4'd1};
  logic [7:0] e[$] = {8'h09};
  logic [7:0] f[$] = {8'hx3};

  initial begin
    $display("open %b %b", a == b, a != b);
    $display("other element %b %b", a == c, a != c);
    $display("same element %b %b", e == f, e != f);
    $display("case same %b %b", a === d, a !== d);
    $display("case differs %b %b", a === b, a !== b);
  end
endmodule
