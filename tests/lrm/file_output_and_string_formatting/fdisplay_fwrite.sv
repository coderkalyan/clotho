// $fdisplay ends its output with a newline and $fwrite does not. In both, every string
// literal after the descriptor can hold format specifications.
module fdisplay_fwrite;
  integer f;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f = $fopen("file_output_and_string_formatting_fdisplay_fwrite.txt", "w");
    $fdisplay(f, "a=%0d", 1, " b=%0d", 2);
    $fwrite(f, "c=%0d", 3, " d=%0d", 4);
    $fwrite(f, " end");
    $fclose(f);
    show("file_output_and_string_formatting_fdisplay_fwrite.txt");
  end
endmodule
