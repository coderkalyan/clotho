// 8.5, 11.5.1, 11.5.2, 13.4.1: an element of a parameter, and a part of a member
// of one, can be selected through the handle a function returns. The function is
// still called, once for each select (11.3.5).
class C;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } s_t;
  localparam logic [3:0] B[2] = '{4'b0101, 4'b1010};
  localparam s_t S = 8'ha5;
endclass

module top;
  C c;
  int calls;

  function automatic C pick();
    calls = calls + 1;
    return c;
  endfunction

  logic [3:0] element;
  logic [1:0] part;
  initial begin
    c = new;
    element = pick().B[1];
    $display("element %b, calls %0d", element, calls);
    part = pick().S.a[3:2];
    $display("part of a member %b, calls %0d", part, calls);
  end
endmodule
