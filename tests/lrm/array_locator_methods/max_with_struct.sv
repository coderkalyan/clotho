// The relational operators shall be defined for the type of the with expression (7.12.1).
module top;
  typedef struct {
    int x;
    int y;
  } point_t;
  typedef struct {
    int id;
    point_t pos;
  } shape_t;
  shape_t q[$] = '{'{1, '{3, 4}}, '{2, '{5, 0}}};
  shape_t r[$];
  initial begin
    r = q.max(s) with (s.pos);
    $display("max %0d", r[0].id);
  end
endmodule
