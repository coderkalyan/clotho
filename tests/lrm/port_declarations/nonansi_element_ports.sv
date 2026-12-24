// A non-ANSI port reference can select a structure member or an array element.
typedef struct packed { logic [3:0] a; logic [3:0] b; } st;

module members(.p(s.a), .r(s.b));
  input st s;
endmodule

module elements(.p(arr[1]), .r(arr[0]));
  input [3:0] arr [0:1];
endmodule

module top;
  logic [3:0] p, r;
  members u1(.p(p), .r(r));
  elements u2(.p(p), .r(r));
  initial begin
    p = 4'h1;
    r = 4'h2;
    #1;
    $display("members %h", u1.s);
    $display("elements %h %h", u2.arr[0], u2.arr[1]);
    p = 4'h7;
    #1;
    $display("members %h", u1.s);
    $display("elements %h %h", u2.arr[0], u2.arr[1]);
  end
endmodule
