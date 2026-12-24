// The type of an explicit port is the self-determined type of its expression: a
// part-select is unsigned, even of the whole of a signed vector.
module m(output .part(s[3:0]), output .whole(s));
  logic signed [3:0] s;
  initial begin
    s = 4'sb1000;
    #2;
    s = 4'sb0110;
  end
endmodule

module top;
  wire [7:0] part, whole;
  m u(.part(part), .whole(whole));
  initial begin
    #1;
    $display("part-select %h, signed %h", part, whole);
    #2;
    $display("part-select %h, signed %h", part, whole);
  end
endmodule
