// An int is not assignment compatible with an enumerated type.
module test;
  typedef enum {RED, GREEN, BLUE} color_t;
  int i;

  covergroup cg;
    color_t cp: coverpoint i {
      bins g = {GREEN};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    i = 1;
    c.sample();
  end
endmodule
