// A comma at the end of the argument list is an empty argument, also when nothing else
// follows the descriptor or the output variable. It gives one space.
module empty_argument_alone;
  integer f;
  string s;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("$fwrite [");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f = $fopen("file_output_and_string_formatting_empty_argument_alone.txt", "w");
    $fwrite(f, );
    $fclose(f);
    show("file_output_and_string_formatting_empty_argument_alone.txt");
    $swrite(s, );
    $display("$swrite [%s]", s);
  end
endmodule
