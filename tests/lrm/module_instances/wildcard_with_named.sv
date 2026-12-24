// 23.3.2.4: a named connection overrides .* for its port, also when it is empty, and .*
// can stand anywhere in the list.
module top;
  logic [7:0] a = 8'h11, b = 8'h22, c = 8'h33, x = 8'h99;
  show u1(.*, .b(x), .c());
  show u2(.b(x), .*, .c());
  show u3(.b(x), .c(), .*);
  initial begin
    #1;
    $display("first: a=%h b=%h c=%h", u1.a, u1.b, u1.c);
    $display("middle: a=%h b=%h c=%h", u2.a, u2.b, u2.c);
    $display("last: a=%h b=%h c=%h", u3.a, u3.b, u3.c);
  end
endmodule

module show(input wire [7:0] a, b, c);
endmodule
