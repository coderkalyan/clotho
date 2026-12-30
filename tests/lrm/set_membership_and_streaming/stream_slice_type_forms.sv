// 11.4.14.2: the slice type can come from a package or a parameter, or be an unpacked struct; its bits count.
package p;
  typedef logic [11:0] twelve_t;
  localparam int W = 12;
endpackage

module top #(parameter type T = shortint);
  typedef struct {
    byte a;
    shortint b;
  } rec_t;
  logic [47:0] v = 48'h123456789ABC;
  logic [47:0] r;
  initial begin
    r = {<<p::twelve_t{v}};
    $display("package type %h", r);
    r = {<<p::W{v}};
    $display("package constant %h", r);
    r = {<<T{v}};
    $display("type parameter %h", r);
    r = {<<rec_t{v}};
    $display("unpacked struct %h", r);
  end
endmodule
