// An ANSI port expression can be an array element, a structure member or a
// concatenation. The rest of the array or structure is not part of the port: at time
// 2 only the member outside port f changes, at time 4 the element outside port p.
module m(input .p(arr[1]), input .c({hi, lo}), output .f(s.f));
  logic [3:0] arr [0:1];
  logic [3:0] hi;
  logic [7:0] lo;
  struct { logic [3:0] f; logic [3:0] g; } s;
  initial begin
    arr[0] = 4'h1;
    s.f = 4'h2;
    s.g = 4'h3;
    #2;
    s.g = 4'h9;
    #2;
    s.f = 4'h6;
    arr[0] = 4'h5;
  end
endmodule

module top;
  logic [3:0] p;
  logic [11:0] c;
  wire [3:0] f;
  m u(.p(p), .c(c), .f(f));
  initial begin
    p = 4'h7;
    c = 12'habc;
    #1;
    $display("element %h %h, concat %h %h, member %h", u.arr[0], u.arr[1], u.hi, u.lo, f);
    #1;
    p = 4'h8;
    c = 12'hdef;
    #1;
    $display("element %h %h, concat %h %h, member %h", u.arr[0], u.arr[1], u.hi, u.lo, f);
    #2;
    $display("element %h %h, concat %h %h, member %h", u.arr[0], u.arr[1], u.hi, u.lo, f);
  end
endmodule
